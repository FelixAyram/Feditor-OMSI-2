#include "omsi/path_utf8.hpp"
#include "routegen/footprints.hpp"
#include "routegen/shop_places.hpp"

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <string_view>
#include <thread>
#include <unordered_map>

#define MINIZ_NO_ARCHIVE_APIS
#define MINIZ_NO_ARCHIVE_WRITING_APIS
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "../../third_party/miniz/miniz.h"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;
using Stop = std::function<bool()>;
constexpr double kPi_ = 3.14159265358979323846;

// ---- the net and the disk ----

// The whole answer, or its bytes from..from + size. Empty: none came.
Bytes fetch(const std::string& url, const Stop& stop, std::uint64_t from = 0, std::uint64_t size = 0) {
    const std::wstring u(url.begin(), url.end());
    const std::wstring range = size ? L"Range: bytes=" + std::to_wstring(from) + L"-" + std::to_wstring(from + size - 1) + L"\r\n" : std::wstring();
    if (size > 1500000) // (the answer of one connection to another continent is slow: several at once)
        if (auto b = http::http_get_part(u, from, size, stop); !b.empty() || stop()) return b;
    for (int n = 0; n < 3 && !stop(); ++n) {
        if (n) Sleep(400 * n);
        auto r = size ? http::http_get(u, range) : http::http_get(u);
        if (size ? (r.status == 206 && r.body.size() == size) : (r.status == 200 && !r.body.empty() && r.error.empty())) return std::move(r.body);
        if (r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429) break;
    }
    return {};
}
Bytes read_file(const fs::path& f) {
    std::ifstream in(f, std::ios::binary);
    if (!in) return {};
    return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
void write_file(const fs::path& f, const void* p, std::size_t n) { // whole or not at all
    std::error_code ec;
    fs::create_directories(f.parent_path(), ec);
    fs::path part = f;
    part += ".part" + std::to_string(GetCurrentThreadId());
    bool ok = false;
    {
        std::ofstream o(part, std::ios::binary | std::ios::trunc);
        ok = o && o.write(static_cast<const char*>(p), static_cast<std::streamsize>(n)).flush();
    }
    if (ok) fs::rename(part, f, ec);
    if (!ok || ec) fs::remove(part, ec);
}
template <class F> void several(int n, int threads, const Stop& stop, F&& f) {
    std::atomic<int> next{0};
    std::vector<std::thread> v;
    for (int t = 0; t < (std::min)(n, threads); ++t)
        v.emplace_back([&] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            for (int i; (i = next++) < n && !stop();) {
                try {
                    f(i);
                } catch (const std::exception& e) {
                    log::warn(std::string("routegen: footprints: ") + e.what());
                }
            }
        });
    for (auto& t : v) t.join();
}

std::optional<Bytes> inflate(const std::uint8_t* p, std::size_t n, bool zlib) {
    std::size_t got = 0;
    void* q = tinfl_decompress_mem_to_heap(p, n, &got, zlib ? TINFL_FLAG_PARSE_ZLIB_HEADER : 0);
    if (!q) return std::nullopt;
    Bytes out(static_cast<const std::uint8_t*>(q), static_cast<const std::uint8_t*>(q) + got);
    mz_free(q);
    return out;
}
std::optional<Bytes> gunzip(const Bytes& b) {
    if (b.size() < 18 || b[0] != 0x1f || b[1] != 0x8b || b[2] != 8) return std::nullopt;
    std::size_t at = 10;
    if (b[3] & 4) at += 2 + b[10] + (static_cast<std::size_t>(b[11]) << 8);
    for (const int bit : {8, 16}) // its name, a comment
        if (b[3] & bit) {
            while (at < b.size() && b[at]) ++at;
            ++at;
        }
    if (b[3] & 2) at += 2;
    if (at + 8 >= b.size()) return std::nullopt;
    return inflate(b.data() + at, b.size() - at - 8, false);
}

// ---- PMTiles (version 3): one file of map tiles on a plain web server, read by asking for the bytes needed only ----

bool varint(const std::uint8_t*& p, const std::uint8_t* end, std::uint64_t& v) {
    v = 0;
    for (int shift = 0; shift < 64 && p < end; shift += 7) {
        const std::uint8_t x = *p++;
        v |= static_cast<std::uint64_t>(x & 0x7f) << shift;
        if (!(x & 0x80)) return true;
    }
    return false;
}
struct Entry {
    std::uint64_t id = 0, offset = 0, length = 0, run = 0; // run 0: a directory further down
};
std::vector<Entry> directory(const Bytes& b) {
    const std::uint8_t *p = b.data(), *end = p + b.size();
    std::uint64_t n = 0, v = 0, id = 0;
    if (!varint(p, end, n) || n > b.size()) return {}; // (each entry takes four bytes at least)
    std::vector<Entry> o(static_cast<std::size_t>(n));
    for (auto& e : o) {
        if (!varint(p, end, v)) return {};
        e.id = id += v;
    }
    for (auto& e : o)
        if (!varint(p, end, e.run)) return {};
    for (auto& e : o)
        if (!varint(p, end, e.length)) return {};
    for (std::size_t i = 0; i < o.size(); ++i) {
        if (!varint(p, end, v) || (v == 0 && i == 0)) return {};
        o[i].offset = v == 0 ? o[i - 1].offset + o[i - 1].length : v - 1;
    }
    return o;
}
const Entry* find(const std::vector<Entry>& d, std::uint64_t id) {
    auto it = std::upper_bound(d.begin(), d.end(), id, [](std::uint64_t v, const Entry& e) { return v < e.id; });
    if (it == d.begin()) return nullptr;
    --it;
    return it->run == 0 || id - it->id < it->run ? &*it : nullptr;
}
// A tile's number: the tiles of all lower zooms first, then along a Hilbert curve.
std::uint64_t tile_id(int z, std::uint64_t x, std::uint64_t y) {
    std::uint64_t d = 0;
    for (std::uint64_t s = z ? std::uint64_t{1} << (z - 1) : 0; s > 0; s >>= 1) {
        const std::uint64_t rx = (x & s) ? 1 : 0, ry = (y & s) ? 1 : 0;
        d += s * s * ((3 * rx) ^ ry);
        if (ry == 0) { // (the quadrant turned)
            if (rx == 1) x = s - 1 - x, y = s - 1 - y;
            std::swap(x, y);
        }
    }
    return ((std::uint64_t{1} << (2 * z)) - 1) / 3 + d;
}

struct Archive {
    std::string url;
    std::uint64_t leaves = 0, data = 0;
    int internal = 0, packed = 0, max_zoom = 0; // 1 not packed, 2 gzip
    std::vector<Entry> root;
    std::map<std::uint64_t, std::vector<Entry>> leaf; // by offset

    static std::optional<Bytes> unpack(int how, Bytes b) {
        if (how <= 1) return b;
        return how == 2 ? gunzip(b) : std::nullopt;
    }
    bool open(const Stop& stop) {
        const Bytes h = fetch(url, stop, 0, 16384); // (the header and, in every archive, the root directory)
        if (h.size() < 127 || std::memcmp(h.data(), "PMTiles", 7) != 0 || h[7] != 3) return false;
        const auto u = [&](std::size_t i) {
            std::uint64_t v = 0;
            std::memcpy(&v, h.data() + i, 8);
            return v;
        };
        const std::uint64_t at = u(8), size = u(16);
        leaves = u(40), data = u(56), internal = h[97], packed = h[98], max_zoom = h[101];
        if (size == 0 || size > (1u << 24)) return false;
        auto raw = at + size <= h.size() ? Bytes(h.begin() + static_cast<std::ptrdiff_t>(at), h.begin() + static_cast<std::ptrdiff_t>(at + size)) : fetch(url, stop, at, size);
        const auto d = unpack(internal, std::move(raw));
        if (d) root = directory(*d);
        return !root.empty();
    }
    // Where a tile lies. False: no answer; e.length 0: the archive has none there.
    bool where(int z, int x, int y, const Stop& stop, Entry& e) {
        e = {};
        const auto id = tile_id(z, static_cast<std::uint64_t>(x), static_cast<std::uint64_t>(y));
        const Entry* f = find(root, id);
        for (int deep = 0; deep < 4; ++deep) {
            if (!f) return true;
            if (f->run > 0) return e = *f, true;
            auto it = leaf.find(f->offset);
            if (it == leaf.end()) {
                const auto d = unpack(internal, fetch(url, stop, leaves + f->offset, f->length));
                if (!d) return false;
                it = leaf.emplace(f->offset, directory(*d)).first;
                if (it->second.empty()) return false;
            }
            f = find(it->second, id);
        }
        return false;
    }
};

// ---- Mapbox vector tiles: the polygons of the layer "building" ----

using Ring = std::vector<std::pair<std::int64_t, std::int64_t>>; // in the tile's units, y down
struct Feature {
    std::string id, kind, group;
    double height = 0, floors = 0;
    bool under = false; // below the ground
    std::vector<Ring> rings;
    bool part = false; // of the layer building_part
    Footprint of;      // what is said of one
    Tags roof_tags;    // (Footprint::roof_tags)
};
struct Layer {
    std::int64_t extent = 4096;
    std::vector<Feature> v;
};
struct Field { // one of a message
    std::uint64_t no = 0, n = 0; // its number; its value, when it is a whole number
    double real = 0;
    int type = 0; // 0 n, 1 real, 2 bytes, 5 real
    const std::uint8_t *p = nullptr, *end = nullptr;
};
bool field(const std::uint8_t*& p, const std::uint8_t* end, Field& f) { // false at the end; a broken message ends there
    std::uint64_t key = 0;
    if (p >= end || !varint(p, end, key)) return false;
    f = {};
    f.no = key >> 3, f.type = static_cast<int>(key & 7);
    if (f.type == 0) return varint(p, end, f.n);
    if (f.type == 1) {
        if (end - p < 8) return false;
        std::memcpy(&f.real, p, 8);
        p += 8;
        return true;
    }
    if (f.type == 5) {
        if (end - p < 4) return false;
        float x = 0;
        std::memcpy(&x, p, 4);
        f.real = x, p += 4;
        return true;
    }
    if (f.type != 2 || !varint(p, end, f.n) || f.n > static_cast<std::uint64_t>(end - p)) return false;
    f.p = p, f.end = p + f.n, p = f.end;
    return true;
}
std::int64_t zigzag(std::uint64_t v) { return static_cast<std::int64_t>(v >> 1) ^ -static_cast<std::int64_t>(v & 1); }

struct Value {
    std::string s;
    double n = 0;
};
Value value_of(const std::uint8_t* p, const std::uint8_t* end) {
    Value v;
    Field f;
    if (!field(p, end, f)) return v;
    if (f.no == 1 && f.type == 2) v.s.assign(reinterpret_cast<const char*>(f.p), static_cast<std::size_t>(f.end - f.p)), v.n = std::atof(v.s.c_str());
    else if (f.no == 2 || f.no == 3) v.n = f.real;
    else if (f.no == 4) v.n = static_cast<double>(static_cast<std::int64_t>(f.n));
    else if (f.no == 5 || f.no == 7) v.n = static_cast<double>(f.n);
    else if (f.no == 6) v.n = static_cast<double>(zigzag(f.n));
    return v;
}
std::vector<Ring> rings_of(const std::uint8_t* p, const std::uint8_t* end) {
    std::vector<Ring> out;
    Ring cur;
    std::int64_t x = 0, y = 0;
    std::uint64_t c = 0, a = 0, b = 0;
    while (p < end && varint(p, end, c)) {
        const auto what = c & 7, n = c >> 3;
        if (what == 7) {
            if (cur.size() >= 3) out.push_back(std::move(cur));
            cur.clear();
            continue;
        }
        if (what != 1 && what != 2) return out;
        for (std::uint64_t i = 0; i < n; ++i) {
            if (!varint(p, end, a) || !varint(p, end, b)) return out;
            x += zigzag(a), y += zigzag(b);
            if (what == 1) cur.clear();
            cur.push_back({x, y});
        }
    }
    return out;
}
std::uint64_t fnv(const std::string& s) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const unsigned char c : s) h = (h ^ c) * 0x100000001b3ull;
    return h;
}
Layer read_tile(const Bytes& b, const std::string& tile) {
    Layer out;
    const std::uint8_t *p = b.data(), *end = p + b.size();
    for (Field l; field(p, end, l);) {
        if (l.no != 3 || l.type != 2) continue;
        std::string name;
        std::vector<std::string> keys;
        std::vector<Value> values;
        std::vector<Field> raw;
        std::int64_t extent = 4096;
        const std::uint8_t* q = l.p;
        for (Field f; field(q, l.end, f);) {
            if (f.no == 1 && f.type == 2) name.assign(reinterpret_cast<const char*>(f.p), static_cast<std::size_t>(f.end - f.p));
            else if (f.no == 2 && f.type == 2) raw.push_back(f);
            else if (f.no == 3 && f.type == 2) keys.emplace_back(reinterpret_cast<const char*>(f.p), static_cast<std::size_t>(f.end - f.p));
            else if (f.no == 4 && f.type == 2) values.push_back(value_of(f.p, f.end));
            else if (f.no == 5 && f.type == 0) extent = (std::max)(std::int64_t{1}, static_cast<std::int64_t>(f.n));
        }
        if (name != "building" && name != "building_part") continue;
        out.extent = extent;
        for (const Field& r : raw) {
            Feature o;
            o.part = name != "building";
            std::uint64_t kind = 0, id = 0;
            const std::uint8_t* s = r.p;
            for (Field f; field(s, r.end, f);) {
                if (f.no == 1 && f.type == 0) id = f.n;
                else if (f.no == 3 && f.type == 0) kind = f.n;
                else if (f.no == 4 && f.type == 2) o.rings = rings_of(f.p, f.end);
                else if (f.no == 2 && f.type == 2) {
                    std::uint64_t k = 0, v = 0;
                    for (const std::uint8_t* t = f.p; t < f.end && varint(t, f.end, k) && varint(t, f.end, v);) {
                        if (k >= keys.size() || v >= values.size()) continue;
                        const auto& key = keys[static_cast<std::size_t>(k)];
                        const auto& val = values[static_cast<std::size_t>(v)];
                        if (key == "id") o.id = val.s;
                        else if (key == "class") o.kind = val.s;
                        else if (key == "subtype") o.group = val.s;
                        else if (key == "height") o.height = val.n;
                        else if (key == "num_floors") o.floors = val.n;
                        else if (!o.part && key == "roof_shape") o.roof_tags.push_back({"roof:shape", val.s});
                        else if (!o.part && key == "roof_color") o.roof_tags.push_back({"roof:colour", val.s});
                        else if (!o.part && (key == "roof_height" || key == "roof_direction")) o.roof_tags.push_back({key == "roof_height" ? "roof:height" : "roof:direction", val.s.empty() ? std::to_string(val.n) : val.s});
                        else if (key == "is_underground") o.under = val.n != 0 || val.s == "true";
                        else if (!o.part) continue;
                        else if (key == "building_id") o.of.parent = fnv(val.s);
                        else if (key == "min_height") o.of.low = val.n;
                        else if (key == "min_floor") o.of.low_floors = static_cast<int>((std::clamp)(val.n, 0.0, 200.0));
                        else if (key == "roof_shape") o.of.roof = val.s;
                        else if (key == "roof_height") o.of.roof_high = val.n;
                        else if (key == "roof_direction") o.of.roof_way = val.n;
                        else if (key == "roof_orientation") o.of.roof_across = val.s == "across";
                        else if (key == "facade_material") o.of.wall_of = val.s;
                        else if (key == "roof_material") o.of.roof_of = val.s;
                        else if (key == "facade_color") o.of.wall_colour = val.s;
                        else if (key == "roof_color") o.of.roof_colour = val.s;
                    }
                }
            }
            if (kind != 3 || o.rings.empty() || o.under) continue;
            if (o.id.empty()) o.id = tile + "/" + std::to_string(id);
            out.v.push_back(std::move(o));
        }
    }
    return out;
}

double area2(const Ring& r) {
    double s = 0;
    for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) s += static_cast<double>(r[j].first) * static_cast<double>(r[i].second) - static_cast<double>(r[i].first) * static_cast<double>(r[j].second);
    return s;
}
// A ring cut to the tile's own square (what lies beyond is the neighbour tile's).
Ring cut(const Ring& r, std::int64_t extent) {
    std::vector<std::pair<double, double>> p;
    for (const auto& q : r) p.push_back({static_cast<double>(q.first), static_cast<double>(q.second)});
    const double e = static_cast<double>(extent);
    for (int side = 0; side < 4; ++side) {
        const auto in = [&](const std::pair<double, double>& q) { return side == 0 ? q.first : side == 1 ? e - q.first : side == 2 ? q.second : e - q.second; };
        std::vector<std::pair<double, double>> o;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const auto a = p[i], b = p[(i + 1) % p.size()];
            const double da = in(a), db = in(b);
            if (da >= 0) o.push_back(a);
            if ((da >= 0) != (db >= 0)) {
                const double t = da / (da - db);
                o.push_back({a.first + (b.first - a.first) * t, a.second + (b.second - a.second) * t});
            }
        }
        p = std::move(o);
    }
    Ring o;
    for (const auto& q : p) o.push_back({std::llround(q.first), std::llround(q.second)});
    return o;
}

constexpr int kZoom = 14; // the zoom whose tiles carry every building with all it is known by
const char* const kBucket = "https://overturemaps-extras-us-west-2.s3.us-west-2.amazonaws.com";

struct Tile {
    int x = 0, y = 0;
    Layer l;
};
// The tiles' buildings, each once: one on the edge of two tiles is in both, whole in one of them as the tiles overlap a
// little; a hall too large for that is taken in pieces, each tile's own.
void join(const std::vector<Tile>& tiles, std::vector<Footprint>& out, std::vector<Footprint>* parts) {
    struct Piece {
        const Tile* t;
        const Feature* f;
        bool whole;
    };
    std::vector<const std::string*> order;
    std::unordered_map<std::string, std::vector<Piece>> by_id;
    for (const auto& t : tiles) {
        std::int64_t reach = 1; // how far the tile's data goes past its edges
        for (const auto& f : t.l.v)
            for (const auto& r : f.rings)
                for (const auto& [x, y] : r) reach = (std::max)({reach, -x, -y, x - t.l.extent, y - t.l.extent});
        for (const auto& f : t.l.v) {
            bool whole = true;
            for (const auto& r : f.rings)
                for (const auto& [x, y] : r) whole &= x > -reach && y > -reach && x < t.l.extent + reach && y < t.l.extent + reach;
            const auto [it, fresh] = by_id.try_emplace(f.id);
            if (fresh) order.push_back(&it->first); // (a node of an unordered_map stays where it is)
            it->second.push_back({&t, &f, whole});
        }
    }
    const double z = static_cast<double>(1 << kZoom);
    for (const std::string* id : order) {
        const auto& all = by_id.find(*id)->second;
        const auto one = std::find_if(all.begin(), all.end(), [](const Piece& p) { return p.whole; });
        const bool several_ = one == all.end();
        int n = 0;
        for (auto p = several_ ? all.begin() : one; p != all.end(); ++p) {
            for (const auto& ring : p->f->rings) {
                const Ring r = several_ ? cut(ring, p->t->l.extent) : ring;
                if (r.size() < 3 || area2(r) <= 0) continue; // (the outer ones run clockwise on the screen, y down)
                Footprint o = p->f->of;
                o.part = p->f->part;
                o.key = fnv(n ? *id + "#" + std::to_string(n) : *id);
                ++n;
                for (const auto& [x, y] : r) {
                    const double mx = (p->t->x + static_cast<double>(x) / static_cast<double>(p->t->l.extent)) / z, my = (p->t->y + static_cast<double>(y) / static_cast<double>(p->t->l.extent)) / z;
                    o.outer.push_back({std::atan(std::sinh(kPi_ * (1 - 2 * my))) * 180 / kPi_, mx * 360 - 180});
                }
                o.height = std::isfinite(p->f->height) && p->f->height > 0 ? p->f->height : 0;
                o.floors = p->f->floors >= 0.5 && p->f->floors < 200 ? static_cast<int>(p->f->floors + 0.5) : 0;
                o.kind = p->f->kind, o.group = p->f->group, o.roof_tags = p->f->roof_tags;
                if (!o.part) out.push_back(std::move(o));
                else if (parts) parts->push_back(std::move(o));
            }
            if (!several_) break;
        }
    }
}

// The newest release a listing of the bucket names.
std::string newest(const std::string& listing) {
    std::string best;
    const std::string mark = "<Prefix>tiles/";
    for (std::size_t p = listing.find(mark); p != std::string::npos; p = listing.find(mark, p + 1)) {
        const auto from = p + mark.size(), to = listing.find("/</Prefix>", from);
        if (to == std::string::npos || to - from < 10 || to - from > 20) continue;
        const std::string s = listing.substr(from, to - from);
        if (s.find_first_not_of("0123456789-.") == std::string::npos && s[0] != '.' && s[0] != '-') best = (std::max)(best, s);
    }
    return best;
}

} // namespace

void footprints_of_tile(const std::vector<std::uint8_t>& tile, int x, int y, std::vector<Footprint>& out, std::vector<Footprint>& parts) {
    join({{x, y, read_tile(tile, std::to_string(x) + "-" + std::to_string(y))}}, out, &parts);
}

bool load_footprints(const std::vector<Box>& boxes, const fs::path& cache, const std::function<bool()>& stop, std::vector<Footprint>& out, std::string& err, std::vector<Footprint>* parts) {
    std::set<std::pair<int, int>> want;
    const double n = static_cast<double>(1 << kZoom);
    const auto tx = [&](double lon) { return (std::clamp)(static_cast<int>(std::floor((lon + 180) / 360 * n)), 0, (1 << kZoom) - 1); };
    const auto ty = [&](double lat) { return (std::clamp)(static_cast<int>(std::floor((1 - std::asinh(std::tan(lat * kPi_ / 180)) / kPi_) / 2 * n)), 0, (1 << kZoom) - 1); };
    for (const auto& b : boxes)
        for (int x = tx(b.w); x <= tx(b.e); ++x)
            for (int y = ty(b.n); y <= ty(b.s); ++y) want.insert({x, y});
    if (want.empty()) return err = "no tiles", false;
    const fs::path dir = cache / "overture";
    const Bytes list = fetch(std::string(kBucket) + "/?list-type=2&prefix=tiles/&delimiter=/", stop);
    std::string release = newest(std::string(list.begin(), list.end()));
    std::error_code ec;
    if (release.empty()) // (no answer: the newest one kept from an earlier time, if any)
        for (const auto& d : fs::directory_iterator(dir, ec))
            if (d.is_directory(ec)) release = (std::max)(release, omsi::path_utf8(d.path().filename()));
    if (stop()) return err = "stopped", false;
    if (release.empty()) return err = "the Overture server does not answer", false;

    std::vector<Tile> tiles;
    for (const auto& [x, y] : want) tiles.push_back({x, y, {}});
    const auto name = [&](const Tile& t) { return std::to_string(kZoom) + "-" + std::to_string(t.x) + "-" + std::to_string(t.y); };
    const auto file = [&](const Tile& t) { return dir / release / (name(t) + ".mvt.gz"); };
    Archive a;
    a.url = std::string(kBucket) + "/tiles/" + release + "/buildings.pmtiles";
    std::vector<Entry> at(tiles.size());
    std::vector<char> state(tiles.size(), 0); // 0 to fetch, 1 kept on disk, 2 not to be had
    bool open = false;
    int lost = 0;
    for (std::size_t i = 0; i < tiles.size() && !stop(); ++i) {
        if (fs::exists(file(tiles[i]), ec)) {
            state[i] = 1;
            continue;
        }
        if (!open) {
            if (!a.open(stop) || a.max_zoom < kZoom) {
                for (std::size_t k = i; k < tiles.size(); ++k)
                    if (!fs::exists(file(tiles[k]), ec)) state[k] = 2, ++lost;
                    else state[k] = 1;
                break;
            }
            open = true;
        }
        if (!a.where(kZoom, tiles[i].x, tiles[i].y, stop, at[i])) state[i] = 2, ++lost;
    }
    std::atomic<int> failed{lost};
    several(static_cast<int>(tiles.size()), 6, stop, [&](int k) {
        const auto i = static_cast<std::size_t>(k);
        if (state[i] == 2) return;
        Bytes b;
        if (state[i] == 1) b = read_file(file(tiles[i]));
        else {
            if (at[i].length) b = fetch(a.url, stop, a.data + at[i].offset, at[i].length);
            if (stop()) return;
            if (at[i].length && b.empty()) {
                ++failed;
                return;
            }
            if (b.empty() || a.packed == 2) write_file(file(tiles[i]), b.data(), b.size()); // (empty: nothing is built there)
        }
        if (b.empty()) return;
        const auto raw = b.size() > 2 && b[0] == 0x1f && b[1] == 0x8b ? gunzip(b) : std::optional<Bytes>(b);
        if (raw) tiles[i].l = read_tile(*raw, name(tiles[i]));
        else { // (broken: fetched again the next time)
            std::error_code e2;
            fs::remove(file(tiles[i]), e2);
            ++failed;
        }
    });
    if (stop()) return err = "stopped", false;
    if (failed > 0) err = std::to_string(failed.load()) + " of " + std::to_string(tiles.size()) + " tiles could not be had";
    if (failed >= static_cast<int>(tiles.size())) return false;
    join(tiles, out, parts);
    log::info("routegen: footprints: " + std::to_string(out.size()) + " buildings of Overture " + release + " in " + std::to_string(tiles.size()) + " tiles" + (err.empty() ? "" : "; " + err));
    return true;
}

} // namespace omsi::routegen
#include "world_atlas.inc.cpp"
#include "canopy.inc.cpp"
#include "shop_places.inc.cpp"
#include "land_cover.inc.cpp"
namespace omsi::routegen {

// ---- the heights: GeoTIFFs of 12.5 km a side with a value every half metre, in a folder for each S2 cell of level 7 ----

namespace {

constexpr int kSide = 512, kKept = kSide / 2; // a tile of theirs; of ours, one value a metre
const char* const kYear = "2023_06_30";
constexpr std::uint64_t kHead = 65536; // (a file's description and where its 3 x 49 x 49 tiles lie are in its first 62 kB)

// The S2 cell of level 7 a place is in, as its token (http://s2geometry.io).
std::string s2_token(double lat, double lon) {
    const double la = lat * kPi_ / 180, lo = lon * kPi_ / 180;
    const double p[3] = {std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)};
    int axis = 0;
    for (int i = 1; i < 3; ++i)
        if (std::fabs(p[i]) >= std::fabs(p[axis])) axis = i;
    const int face = p[axis] < 0 ? axis + 3 : axis;
    double u = 0, v = 0;
    switch (face) {
    case 0: u = p[1] / p[0], v = p[2] / p[0]; break;
    case 1: u = -p[0] / p[1], v = p[2] / p[1]; break;
    case 2: u = -p[0] / p[2], v = -p[1] / p[2]; break;
    case 3: u = p[2] / p[0], v = p[1] / p[0]; break;
    case 4: u = p[2] / p[1], v = -p[0] / p[1]; break;
    default: u = -p[1] / p[2], v = -p[0] / p[2]; break;
    }
    const auto ij = [](double w) {
        const double st = w >= 0 ? 0.5 * std::sqrt(1 + 3 * w) : 1 - 0.5 * std::sqrt(1 - 3 * w);
        return static_cast<std::uint64_t>((std::clamp)(static_cast<std::int64_t>(std::floor(st * 1073741824.0)), std::int64_t{0}, (std::int64_t{1} << 30) - 1));
    };
    const std::uint64_t i = ij(u), j = ij(v);
    // (where each quadrant comes along the curve, by how the curve is turned there)
    static constexpr std::uint64_t kPos[4][4] = {{0, 1, 3, 2}, {0, 3, 1, 2}, {2, 3, 1, 0}, {2, 1, 3, 0}};
    static constexpr int kTurn[4] = {1, 0, 0, 3};
    int turn = face & 1;
    auto id = static_cast<std::uint64_t>(face);
    for (int l = 0; l < 7; ++l) {
        const int bit = 29 - l;
        const auto pos = kPos[turn][((i >> bit) & 1) << 1 | ((j >> bit) & 1)];
        id = id << 2 | pos;
        turn ^= kTurn[pos];
    }
    id = (id << 1 | 1) << (60 - 2 * 7); // (then a one, and zeros to the end)
    std::string s;
    for (int k = 60; k >= 0; k -= 4) s += "0123456789abcdef"[id >> k & 15];
    while (!s.empty() && s.back() == '0') s.pop_back();
    return s;
}

// UTM metres (WGS 84): Krueger's series
void to_utm(double lat, double lon, int zone, bool north, double& x, double& y) {
    constexpr double f = 1 / 298.257223563, n = f / (2 - f), a = 6378137.0;
    static const double kA = a / (1 + n) * (1 + n * n / 4 + n * n * n * n / 64), kE = 2 * std::sqrt(n) / (1 + n);
    static const double kAl[3] = {n / 2 - 2.0 / 3 * n * n + 5.0 / 16 * n * n * n, 13.0 / 48 * n * n - 3.0 / 5 * n * n * n, 61.0 / 240 * n * n * n};
    const double phi = lat * kPi_ / 180, lam = (lon - (zone * 6 - 183)) * kPi_ / 180, s = std::sin(phi);
    const double t = std::sinh(std::atanh(s) - kE * std::atanh(kE * s));
    const double xp = std::atan2(t, std::cos(lam)), ep = std::atanh(std::sin(lam) / std::sqrt(1 + t * t));
    double xi = xp, eta = ep;
    for (int j = 1; j <= 3; ++j) xi += kAl[j - 1] * std::sin(2 * j * xp) * std::cosh(2 * j * ep), eta += kAl[j - 1] * std::cos(2 * j * xp) * std::sinh(2 * j * ep);
    x = 500000 + 0.9996 * kA * eta;
    y = 0.9996 * kA * xi + (north ? 0 : 10000000);
}

} // namespace

struct RoofHeights::File {
    std::string name, stem;
    double x0 = 0, y1 = 0, step = 0; // UTM metres, its north west corner; a value's side
    int w = 0, h = 0, zone = 0;
    bool north = false;
    std::vector<std::uint32_t> at, size; // its tiles', band after band

    [[nodiscard]] int cols() const { return (w + kSide - 1) / kSide; }
    [[nodiscard]] int rows() const { return (h + kSide - 1) / kSide; }
    bool cell(const LatLon& p, int& c, int& r) const {
        double x = 0, y = 0;
        to_utm(p.first, p.second, zone, north, x, y);
        const double a = (x - x0) / step, b = (y1 - y) / step;
        if (!(a >= 0 && b >= 0 && a < w && b < h)) return false;
        c = static_cast<int>(a), r = static_cast<int>(b);
        return true;
    }
    // From its first bytes: three separate bands of 32 bit floats, 512 values a tile, deflate with predictor 3.
    bool read(const Bytes& b) {
        const auto u16 = [&](std::size_t i) { return i + 2 <= b.size() ? static_cast<std::uint32_t>(b[i] | b[i + 1] << 8) : 0u; };
        const auto u32 = [&](std::size_t i) { return u16(i) | u16(i + 2) << 16; };
        const auto f64 = [&](std::size_t i) {
            double v = 0;
            if (i + 8 <= b.size()) std::memcpy(&v, b.data() + i, 8);
            return v;
        };
        if (b.size() < 1024 || b[0] != 'I' || b[1] != 'I' || u16(2) != 42) return false;
        const std::size_t dir = u32(4);
        std::map<std::uint32_t, std::array<std::uint32_t, 3>> tag; // type, how many, the value or where it is
        for (std::uint32_t i = 0; i < u16(dir) && i < 64; ++i) {
            const std::size_t e = dir + 2 + 12 * static_cast<std::size_t>(i);
            tag[u16(e)] = {u16(e + 2), u32(e + 4), u16(e + 2) == 3 && u32(e + 4) == 1 ? u16(e + 8) : u32(e + 8)};
        }
        const auto v = [&](std::uint32_t t) { return tag.count(t) ? tag[t][2] : 0u; };
        w = static_cast<int>(v(256)), h = static_cast<int>(v(257));
        if (w <= 0 || h <= 0 || w > 200000 || h > 200000 || v(259) != 8 || v(277) != 3 || v(284) != 2 || v(317) != 3 || v(322) != kSide || v(323) != kSide) return false;
        const auto n = static_cast<std::uint32_t>(3 * cols() * rows());
        if (tag[324] != std::array<std::uint32_t, 3>{4, n, v(324)} || tag[325] != std::array<std::uint32_t, 3>{4, n, v(325)}) return false;
        if (v(324) + std::size_t{4} * n > b.size() || v(325) + std::size_t{4} * n > b.size() || v(258) + std::size_t{6} > b.size() || u16(v(258)) != 32) return false;
        for (std::uint32_t i = 0; i < n; ++i) at.push_back(u32(v(324) + std::size_t{4} * i)), size.push_back(u32(v(325) + std::size_t{4} * i));
        if (!tag.count(33550) || !tag.count(33922) || !tag.count(34735)) return false;
        step = f64(v(33550));
        x0 = f64(v(33922) + std::size_t{24}) - f64(v(33922)) * step, y1 = f64(v(33922) + std::size_t{32}) + f64(v(33922) + std::size_t{8}) * step;
        std::uint32_t epsg = 0; // (3072: the projected system's)
        for (std::uint32_t i = 4; i + 3 < tag[34735][1]; i += 4)
            if (const std::size_t k = v(34735) + std::size_t{2} * i; u16(k) == 3072 && u16(k + 2) == 0) epsg = u16(k + 6);
        zone = static_cast<int>(epsg % 100), north = epsg / 100 == 326;
        return step > 0 && (epsg / 100 == 326 || epsg / 100 == 327) && zone >= 1 && zone <= 60;
    }
};

RoofHeights::RoofHeights() = default;
RoofHeights::~RoofHeights() = default;
RoofHeights::RoofHeights(RoofHeights&&) noexcept = default;
RoofHeights& RoofHeights::operator=(RoofHeights&&) noexcept = default;

bool RoofHeights::load(const std::vector<LatLon>& places, const fs::path& cache, const std::function<bool()>& stop, std::string& err) {
    const std::string bucket = "https://storage.googleapis.com/open-buildings-temporal-data/";
    const fs::path dir = cache / "alturas";
    std::set<std::string> tokens;
    for (const auto& p : places) tokens.insert(s2_token(p.first, p.second));
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& t : tokens) {
        const fs::path kept = dir / (t + "_" + kYear + ".json");
        Bytes b = read_file(kept);
        if (b.empty()) {
            b = fetch("https://storage.googleapis.com/storage/v1/b/open-buildings-temporal-data/o?prefix=v1/geotiffs/" + t + "_" + kYear + "/&maxResults=1000&fields=items(name)", stop);
            if (b.empty()) return err = "Google's server does not answer", false;
            write_file(kept, b.data(), b.size());
        }
        const std::string s(b.begin(), b.end());
        for (std::size_t p = s.find("\"v1/geotiffs/"); p != std::string::npos; p = s.find("\"v1/geotiffs/", p + 1)) {
            const auto e = s.find('"', p + 1);
            if (e == std::string::npos) break;
            if (std::string q = s.substr(p + 1, e - p - 1); q.size() > 4 && q.compare(q.size() - 4, 4, ".tif") == 0) names.push_back(std::move(q));
        }
    }
    if (names.empty()) return err = "the data has nothing there", false;
    // each file's place, out of its head
    std::vector<std::unique_ptr<File>> all(names.size());
    std::atomic<int> bad{0};
    several(static_cast<int>(names.size()), 8, stop, [&](int k) {
        const auto i = static_cast<std::size_t>(k);
        auto f = std::make_unique<File>();
        f->name = names[i];
        const auto a = f->name.rfind('/');
        f->stem = f->name.substr(a + 1, f->name.size() - a - 5);
        const fs::path kept = dir / (f->stem + ".cabeza");
        Bytes b = read_file(kept);
        if (b.size() != kHead) {
            b = fetch(bucket + f->name, stop, 0, kHead);
            if (!b.empty()) write_file(kept, b.data(), b.size());
        }
        if (f->read(b)) all[i] = std::move(f);
        else ++bad;
    });
    if (stop()) return err = "stopped", false;
    std::set<std::tuple<int, int, int>> want;
    for (auto& f : all) {
        if (!f) continue;
        const int fi = static_cast<int>(files_.size());
        bool used = false;
        for (const auto& p : places)
            if (int c = 0, r = 0; f->cell(p, c, r)) want.insert({fi, c / kSide, r / kSide}), used = true;
        if (used) files_.push_back(std::move(f));
    }
    if (want.empty()) return err = bad > 0 ? "Google's server does not answer" : "the data has nothing there", false;
    const std::vector<std::tuple<int, int, int>> list(want.begin(), want.end());
    std::mutex mu;
    const auto kept_of = [&](const std::tuple<int, int, int>& t) {
        return dir / (files_[static_cast<std::size_t>(std::get<0>(t))]->stem + "_" + std::to_string(std::get<1>(t)) + "_" + std::to_string(std::get<2>(t)) + ".dm");
    };
    constexpr std::size_t kCells = static_cast<std::size_t>(kKept) * kKept;
    std::vector<char> have(list.size(), 0);
    several(static_cast<int>(list.size()), 4, stop, [&](int k) { // the ones read before
        const auto& t = list[static_cast<std::size_t>(k)];
        const Bytes b = read_file(kept_of(t));
        if (b.size() != kCells * 2) return;
        std::vector<std::uint16_t> v(kCells);
        std::memcpy(v.data(), b.data(), b.size());
        std::lock_guard<std::mutex> lk(mu);
        tiles_[t] = std::move(v), have[static_cast<std::size_t>(k)] = 1;
    });
    // The others: a piece is in two bands of its file (how high; how sure it is that a building stands there). Those beside
    // each other lie one after the other in the file and are asked for at once: it is the asking that takes the time.
    struct Part {
        int piece = 0, band = 0; // of list; 0 how high, 1 how sure
        std::uint64_t at = 0, size = 0;
    };
    std::vector<std::vector<Part>> asks;
    {
        std::map<int, std::vector<Part>> by_file;
        for (std::size_t k = 0; k < list.size(); ++k) {
            if (have[k]) continue;
            const auto [fi, tx, ty] = list[k];
            const File& f = *files_[static_cast<std::size_t>(fi)];
            for (int b = 0; b < 2; ++b) {
                const auto i = static_cast<std::size_t>(((b + 1) * f.rows() + ty) * f.cols() + tx);
                by_file[fi].push_back({static_cast<int>(k), b, f.at[i], f.size[i]});
            }
        }
        for (auto& [fi, v] : by_file) {
            std::sort(v.begin(), v.end(), [](const Part& a, const Part& b) { return a.at < b.at; });
            for (const Part& q : v) {
                const bool goes_on = !asks.empty() && files_[static_cast<std::size_t>(fi)].get() == files_[static_cast<std::size_t>(std::get<0>(list[static_cast<std::size_t>(asks.back().front().piece)]))].get() &&
                                     q.at >= asks.back().back().at + asks.back().back().size && q.at - (asks.back().back().at + asks.back().back().size) <= 65536 &&
                                     q.at + q.size - asks.back().front().at <= (1u << 20);
                if (!goes_on) asks.emplace_back();
                asks.back().push_back(q);
            }
        }
    }
    struct Half { // a piece on its way
        std::vector<std::uint16_t> high; // decimetres
        std::vector<char> sure;
    };
    std::vector<Half> half(list.size());
    // one value in every four of a band
    const auto unpack = [](const std::uint8_t* z, std::size_t n, std::vector<float>& o) {
        auto raw = inflate(z, n, true);
        constexpr std::size_t kRow = std::size_t{kSide} * 4;
        if (!raw || raw->size() < kRow * kSide) return false;
        o.assign(kCells, 0.f);
        for (std::size_t y = 0; y < kKept; ++y) {
            std::uint8_t* q = raw->data() + y * 2 * kRow;
            for (std::size_t x = 1; x < kRow; ++x) q[x] = static_cast<std::uint8_t>(q[x] + q[x - 1]);
            for (std::size_t x = 0; x < kKept; ++x) { // (its bytes apart, the highest first)
                const std::uint32_t bits = static_cast<std::uint32_t>(q[x * 2]) << 24 | static_cast<std::uint32_t>(q[kSide + x * 2]) << 16 | static_cast<std::uint32_t>(q[2 * kSide + x * 2]) << 8 | q[3 * kSide + x * 2];
                std::memcpy(&o[y * kKept + x], &bits, 4);
            }
        }
        return true;
    };
    several(static_cast<int>(asks.size()), 14, stop, [&](int a) {
        const auto& ask = asks[static_cast<std::size_t>(a)];
        const File& f = *files_[static_cast<std::size_t>(std::get<0>(list[static_cast<std::size_t>(ask.front().piece)]))];
        const std::uint64_t from = ask.front().at, size = ask.back().at + ask.back().size - from;
        const Bytes z = size ? fetch(bucket + f.name, stop, from, size) : Bytes{};
        if (z.empty()) return;
        std::vector<float> o;
        for (const Part& q : ask) {
            if (q.size == 0 || !unpack(z.data() + (q.at - from), static_cast<std::size_t>(q.size), o)) continue;
            std::vector<std::uint16_t> high;
            std::vector<char> sure;
            if (q.band == 0) {
                high.assign(kCells, 0);
                for (std::size_t i = 0; i < kCells; ++i)
                    if (o[i] > 0.f && o[i] <= 100.f) high[i] = static_cast<std::uint16_t>((std::max)(1.f, o[i] * 10.f + 0.5f));
            } else {
                sure.assign(kCells, 0);
                for (std::size_t i = 0; i < kCells; ++i) sure[i] = o[i] >= 0.33f;
            }
            Half whole;
            {
                std::lock_guard<std::mutex> lk(mu);
                Half& h = half[static_cast<std::size_t>(q.piece)];
                if (q.band == 0) h.high = std::move(high);
                else h.sure = std::move(sure);
                if (h.high.empty() || h.sure.empty()) continue;
                whole = std::move(h);
                h = {};
            }
            for (std::size_t i = 0; i < kCells; ++i)
                if (!whole.sure[i]) whole.high[i] = 0;
            const auto& t = list[static_cast<std::size_t>(q.piece)];
            write_file(kept_of(t), whole.high.data(), whole.high.size() * 2);
            std::lock_guard<std::mutex> lk(mu);
            tiles_[t] = std::move(whole.high), have[static_cast<std::size_t>(q.piece)] = 1;
        }
    });
    const auto lost = std::count(have.begin(), have.end(), char{0});
    if (stop()) return err = "stopped", false;
    if (lost > 0) err = std::to_string(lost) + " of " + std::to_string(list.size()) + " pieces could not be had";
    log::info("routegen: heights of buildings: " + std::to_string(tiles_.size()) + " pieces of Google's 2.5D data" + (asks.empty() ? " (all kept from before)" : " (" + std::to_string(asks.size()) + " requests)") + (err.empty() ? "" : "; " + err));
    return !tiles_.empty();
}

double RoofHeights::at(const LatLon& p) const {
    for (std::size_t i = 0; i < files_.size(); ++i) {
        int c = 0, r = 0;
        if (!files_[i]->cell(p, c, r)) continue;
        const auto it = tiles_.find({static_cast<int>(i), c / kSide, r / kSide});
        if (it == tiles_.end()) continue;
        if (const auto v = it->second[static_cast<std::size_t>((r % kSide) / 2 * kKept + (c % kSide) / 2)]) return v * 0.1;
    }
    return 0;
}

double RoofHeights::of(const std::vector<LatLon>& inside) const {
    if (tiles_.empty()) return 0;
    std::vector<double> v;
    for (const auto& p : inside)
        if (const double h = at(p); h > 0) v.push_back(h);
    if (v.empty() || v.size() * 3 < inside.size()) return 0;
    std::sort(v.begin(), v.end());
    return v[(v.size() - 1) * 3 / 4];
}

} // namespace omsi::routegen
