#include "earth3d.hpp"

#include "omsi/http_client.hpp"
#include "omsi/logger.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>

namespace omsi::app::earth3d {
namespace {

constexpr const char* kBase = "https://kh.google.com/rt/earth/";
constexpr std::size_t kMaxNodes = 700; // safety cap for one request

std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

std::filesystem::path cache_dir() {
    wchar_t tmp[MAX_PATH + 1]{};
    const DWORD n = GetTempPathW(MAX_PATH, tmp);
    std::filesystem::path d = (n > 0 ? std::filesystem::path(tmp) : std::filesystem::current_path()) / L"Feditor_google3d";
    std::error_code ec;
    std::filesystem::create_directories(d, ec);
    return d;
}

// ---- protobuf wire format (only what these messages use) ----
struct Pb {
    const std::uint8_t* p = nullptr;
    const std::uint8_t* end = nullptr;
    Pb() = default;
    Pb(const std::uint8_t* b, std::size_t n) : p(b), end(b + n) {}
    [[nodiscard]] bool more() const { return p < end; }
    std::uint64_t varint() {
        std::uint64_t v = 0;
        for (int sh = 0; p < end && sh < 64; sh += 7) {
            const std::uint8_t b = *p++;
            v |= static_cast<std::uint64_t>(b & 0x7Fu) << sh;
            if (!(b & 0x80u)) break;
        }
        return v;
    }
    // next field: number and wire type; false at the end
    bool next(std::uint32_t& field, std::uint32_t& wire) {
        if (p >= end) return false;
        const std::uint64_t k = varint();
        field = static_cast<std::uint32_t>(k >> 3);
        wire = static_cast<std::uint32_t>(k & 7u);
        return true;
    }
    Pb bytes() {
        const std::size_t n = static_cast<std::size_t>(varint());
        const std::size_t avail = static_cast<std::size_t>(end - p);
        Pb out(p, (std::min)(n, avail));
        p += (std::min)(n, avail);
        return out;
    }
    double f64() {
        double d = 0.0;
        if (end - p >= 8) std::memcpy(&d, p, 8);
        p += 8;
        return d;
    }
    float f32() {
        float f = 0.f;
        if (end - p >= 4) std::memcpy(&f, p, 4);
        p += 4;
        return f;
    }
    void skip(std::uint32_t wire) {
        switch (wire) {
        case 0: varint(); break;
        case 1: p += 8; break;
        case 2: (void)bytes(); break;
        case 5: p += 4; break;
        default: p = end; break;
        }
        if (p > end) p = end;
    }
    [[nodiscard]] std::string str() const { return std::string(reinterpret_cast<const char*>(p), static_cast<std::size_t>(end - p)); }
    [[nodiscard]] std::size_t size() const { return static_cast<std::size_t>(end - p); }
};

void read_doubles(Pb& pb, std::uint32_t wire, std::vector<double>& out) {
    if (wire == 2) {
        Pb s = pb.bytes();
        while (s.size() >= 8) out.push_back(s.f64());
    } else if (wire == 1) {
        out.push_back(pb.f64());
    } else {
        pb.skip(wire);
    }
}
void read_floats(Pb& pb, std::uint32_t wire, std::vector<float>& out) {
    if (wire == 2) {
        Pb s = pb.bytes();
        while (s.size() >= 4) out.push_back(s.f32());
    } else if (wire == 5) {
        out.push_back(pb.f32());
    } else {
        pb.skip(wire);
    }
}

// ---- octree metadata ----
constexpr int kFlagLeaf = 4, kFlagNoData = 8, kFlagImageryEpoch = 16;

struct Node {
    int flags = 0;
    std::uint32_t epoch = 0;
    bool has_bulk_epoch = false;
    std::uint32_t bulk_epoch = 0;
    bool has_imagery = false;
    std::uint32_t imagery_epoch = 0;
    bool has_obb = false;
    double c[3]{};       // box centre (earth-centred metres)
    double radius = 0.0; // bounding sphere of the box
};

struct Bulk {
    std::string path;
    std::uint32_t head_epoch = 0;
    double head_center[3]{};
    std::vector<float> mpt; // metres per texel per relative level
    std::uint32_t default_imagery = 0;
    std::map<std::string, Node> nodes; // relative path (1..4 octants) -> node
};

bool parse_bulk(const std::vector<std::uint8_t>& body, Bulk& b) {
    Pb pb(body.data(), body.size());
    struct Raw {
        std::uint32_t pf = 0;
        Node n;
        std::string obb;
        bool has_mpt = false;
        float mpt = 0.f;
    };
    std::vector<Raw> raws;
    std::vector<double> hc;
    std::uint32_t f = 0, w = 0;
    while (pb.next(f, w)) {
        if (f == 1 && w == 2) {
            Pb m = pb.bytes();
            Raw r;
            std::uint32_t g = 0, ww = 0;
            while (m.next(g, ww)) {
                if (g == 1 && ww == 0) r.pf = static_cast<std::uint32_t>(m.varint());
                else if (g == 2 && ww == 0) r.n.epoch = static_cast<std::uint32_t>(m.varint());
                else if (g == 5 && ww == 0) {
                    r.n.has_bulk_epoch = true;
                    r.n.bulk_epoch = static_cast<std::uint32_t>(m.varint());
                } else if (g == 3 && ww == 2) r.obb = m.bytes().str();
                else if (g == 4 && ww == 5) {
                    r.has_mpt = true;
                    r.mpt = m.f32();
                } else if (g == 7 && ww == 0) {
                    r.n.has_imagery = true;
                    r.n.imagery_epoch = static_cast<std::uint32_t>(m.varint());
                } else m.skip(ww);
            }
            raws.push_back(std::move(r));
        } else if (f == 2 && w == 2) {
            Pb k = pb.bytes();
            std::uint32_t g = 0, ww = 0;
            while (k.next(g, ww)) {
                if (g == 2 && ww == 0) b.head_epoch = static_cast<std::uint32_t>(k.varint());
                else k.skip(ww);
            }
        } else if (f == 3) read_doubles(pb, w, hc);
        else if (f == 4) read_floats(pb, w, b.mpt);
        else if (f == 5 && w == 0) b.default_imagery = static_cast<std::uint32_t>(pb.varint());
        else pb.skip(w);
    }
    if (hc.size() >= 3)
        for (int i = 0; i < 3; ++i) b.head_center[i] = hc[static_cast<std::size_t>(i)];
    for (auto& r : raws) {
        // path_and_flags: 2 bits (level - 1), then 3 bits per octant, then the flags
        std::uint32_t v = r.pf;
        const int level = 1 + static_cast<int>(v & 3u);
        v >>= 2;
        std::string rel;
        for (int i = 0; i < level; ++i) {
            rel.push_back(static_cast<char>('0' + (v & 7u)));
            v >>= 3;
        }
        r.n.flags = static_cast<int>(v);
        if (r.obb.size() == 15) {
            const float mpt = r.has_mpt ? r.mpt
                                        : (static_cast<std::size_t>(level - 1) < b.mpt.size()
                                               ? b.mpt[static_cast<std::size_t>(level - 1)]
                                               : 1.f);
            const auto* d = reinterpret_cast<const std::uint8_t*>(r.obb.data());
            std::int16_t c16[3];
            std::memcpy(c16, d, 6);
            for (int i = 0; i < 3; ++i) r.n.c[i] = c16[i] * static_cast<double>(mpt) + b.head_center[i];
            const double e0 = d[6] * static_cast<double>(mpt), e1 = d[7] * static_cast<double>(mpt),
                         e2 = d[8] * static_cast<double>(mpt);
            r.n.radius = std::sqrt(e0 * e0 + e1 * e1 + e2 * e2);
            r.n.has_obb = true;
        }
        b.nodes[rel] = r.n;
    }
    return !b.nodes.empty();
}

// ---- mesh ----
void strip_to_tris(const std::vector<std::uint32_t>& s, std::vector<std::uint32_t>& out) {
    for (std::size_t i = 2; i < s.size(); ++i) {
        std::uint32_t a = s[i - 2], b = s[i - 1], c = s[i];
        if (a == b || b == c || a == c) continue;
        if (i & 1u) std::swap(a, b);
        out.push_back(a);
        out.push_back(b);
        out.push_back(c);
    }
}

bool decode_node(const std::vector<std::uint8_t>& body, const std::string& path, const std::filesystem::path& dir,
                 double planet_r, std::vector<NodeMesh>& out) {
    Pb pb(body.data(), body.size());
    std::vector<double> m;
    std::vector<Pb> meshes;
    std::uint32_t f = 0, w = 0;
    while (pb.next(f, w)) {
        if (f == 1) read_doubles(pb, w, m);
        else if (f == 2 && w == 2) meshes.push_back(pb.bytes());
        else pb.skip(w);
    }
    if (m.size() != 16 || meshes.empty()) return false;
    int mi = 0;
    for (auto& mp : meshes) {
        Pb verts, tex_coords, indices, layers;
        std::vector<float> uvos;
        Pb tex_data;
        int tex_fmt = 0;
        std::uint32_t g = 0, ww = 0;
        while (mp.next(g, ww)) {
            if (g == 1 && ww == 2) verts = mp.bytes();
            else if (g == 7 && ww == 2) tex_coords = mp.bytes();
            else if (g == 3 && ww == 2) indices = mp.bytes();
            else if (g == 8 && ww == 2) layers = mp.bytes();
            else if (g == 10) read_floats(mp, ww, uvos);
            else if (g == 6 && ww == 2) {
                Pb t = mp.bytes();
                std::uint32_t h = 0, w3 = 0;
                bool got = false;
                while (t.next(h, w3)) {
                    if (h == 1 && w3 == 2 && !got) {
                        tex_data = t.bytes();
                        got = true;
                    } else if (h == 2 && w3 == 0) tex_fmt = static_cast<int>(t.varint());
                    else t.skip(w3);
                }
            } else mp.skip(ww);
        }
        const std::size_t n = verts.size() / 3;
        if (n == 0 || tex_fmt != 1 || tex_data.size() == 0) continue;
        if (tex_coords.size() != 4 + 4 * n) continue;
        NodeMesh nm;
        nm.path = path;
        // positions: three planes of byte deltas (x, y, z), wrapping at 256
        std::vector<std::uint8_t> xyz(n * 3);
        {
            std::uint8_t x = 0, y = 0, z = 0;
            for (std::size_t i = 0; i < n; ++i) {
                x = static_cast<std::uint8_t>(x + verts.p[i]);
                y = static_cast<std::uint8_t>(y + verts.p[n + i]);
                z = static_cast<std::uint8_t>(z + verts.p[2 * n + i]);
                xyz[3 * i] = x;
                xyz[3 * i + 1] = y;
                xyz[3 * i + 2] = z;
            }
        }
        // texture coordinates: two moduli, then u-low, v-low, u-high, v-high planes of deltas
        nm.uv.resize(n * 2);
        {
            const std::uint8_t* d = tex_coords.p;
            const std::uint32_t umod = 1u + (d[0] | (d[1] << 8)), vmod = 1u + (d[2] | (d[3] << 8));
            d += 4;
            float off_u = 0.5f, off_v = 0.5f, sc_u = 1.f / static_cast<float>(umod), sc_v = 1.f / static_cast<float>(vmod);
            if (uvos.size() == 4) {
                off_u = uvos[0];
                off_v = uvos[1];
                sc_u = uvos[2];
                sc_v = uvos[3];
            } else {
                off_v -= 1.f / sc_v;
                sc_v = -sc_v;
            }
            std::uint32_t u = 0, v = 0;
            for (std::size_t i = 0; i < n; ++i) {
                u = (u + d[i] + (static_cast<std::uint32_t>(d[2 * n + i]) << 8)) % umod;
                v = (v + d[n + i] + (static_cast<std::uint32_t>(d[3 * n + i]) << 8)) % vmod;
                nm.uv[2 * i] = (static_cast<float>(u) + off_u) * sc_u;
                nm.uv[2 * i + 1] = 1.f - (static_cast<float>(v) + off_v) * sc_v; // (D3D: v down)
            }
        }
        // indices: a strip, each value counted down from the number of zeros seen so far
        std::vector<std::uint32_t> strip;
        {
            Pb ip = indices;
            const std::size_t cnt = static_cast<std::size_t>(ip.varint());
            strip.reserve(cnt);
            std::uint32_t zeros = 0;
            for (std::size_t i = 0; i < cnt && ip.more(); ++i) {
                const std::uint32_t val = static_cast<std::uint32_t>(ip.varint());
                strip.push_back(zeros - val);
                if (val == 0) ++zeros;
            }
        }
        // layers: groups of 8 octant counts per layer; the first three (buildings, ground) are drawn, the
        // rest is water and hidden ground
        if (layers.size() > 0) {
            Pb lp = layers;
            const std::size_t len = static_cast<std::size_t>(lp.varint());
            std::size_t keep = 0;
            for (std::size_t i = 0; i < len && lp.more(); ++i) {
                const std::size_t c = static_cast<std::size_t>(lp.varint());
                if (i < 24) keep += c;
            }
            if (keep < strip.size()) strip.resize(keep);
        }
        bool bad = false;
        for (auto s : strip)
            if (s >= n) {
                bad = true;
                break;
            }
        if (bad) continue;
        strip_to_tris(strip, nm.tris);
        if (nm.tris.empty()) continue;
        nm.llh.resize(n * 3);
        for (std::size_t i = 0; i < n; ++i) {
            const double x = xyz[3 * i], y = xyz[3 * i + 1], z = xyz[3 * i + 2];
            // matrix_globe_from_mesh, column-major
            const double ex = m[0] * x + m[4] * y + m[8] * z + m[12];
            const double ey = m[1] * x + m[5] * y + m[9] * z + m[13];
            const double ez = m[2] * x + m[6] * y + m[10] * z + m[14];
            // Google Earth's globe is a sphere: latitude/longitude straight from the direction, height over the radius
            const double pr = std::sqrt(ex * ex + ey * ey + ez * ez);
            nm.llh[3 * i] = std::atan2(ez, std::sqrt(ex * ex + ey * ey)) * 57.29577951308232;
            nm.llh[3 * i + 1] = std::atan2(ey, ex) * 57.29577951308232;
            nm.llh[3 * i + 2] = pr - planet_r;
        }
        nm.texture = dir / (path + "_" + std::to_string(mi++) + ".jpg");
        std::error_code ec;
        if (!std::filesystem::exists(nm.texture, ec)) {
            const auto tmp = nm.texture.wstring() + L".part";
            {
                std::ofstream o(tmp, std::ios::binary);
                o.write(reinterpret_cast<const char*>(tex_data.p), static_cast<std::streamsize>(tex_data.size()));
            }
            std::filesystem::rename(tmp, nm.texture, ec);
        }
        out.push_back(std::move(nm));
    }
    return true;
}

} // namespace

void ecef_to_llh(double x, double y, double z, double& lat, double& lon, double& h) {
    constexpr double a = 6378137.0, f = 1.0 / 298.257223563;
    constexpr double b = a * (1.0 - f), e2 = f * (2.0 - f);
    const double ep2 = (a * a - b * b) / (b * b);
    const double p = std::sqrt(x * x + y * y);
    const double th = std::atan2(z * a, p * b);
    const double st = std::sin(th), ct = std::cos(th);
    const double la = std::atan2(z + ep2 * b * st * st * st, p - e2 * a * ct * ct * ct);
    const double sl = std::sin(la);
    const double N = a / std::sqrt(1.0 - e2 * sl * sl);
    lat = la * 57.29577951308232;
    lon = std::atan2(y, x) * 57.29577951308232;
    const double cl = std::cos(la);
    h = (std::fabs(cl) > 1e-9) ? p / cl - N : std::fabs(z) - b;
}

Loader::~Loader() {
    ++gen_;
    if (th_.joinable()) th_.join();
}

void Loader::set_status(const std::string& s) {
    std::lock_guard<std::mutex> lk(mu_);
    status_ = s;
}

std::string Loader::status() const {
    std::lock_guard<std::mutex> lk(mu_);
    return status_;
}

bool Loader::take(std::vector<NodeMesh>& out) {
    std::lock_guard<std::mutex> lk(mu_);
    if (ready_.empty()) return false;
    out = std::move(ready_);
    ready_.clear();
    return true;
}

void Loader::request(const Request& r) {
    const unsigned gen = ++gen_;
    if (th_.joinable()) th_.join();
    {
        std::lock_guard<std::mutex> lk(mu_);
        ready_.clear();
    }
    busy_ = true;
    th_ = std::thread([this, r, gen]() { run(r, gen); });
}

void Loader::run(Request r, unsigned gen) {
    struct Done {
        std::atomic<bool>& b;
        ~Done() { b = false; }
    } done{busy_};
    try {
        (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const auto dir = cache_dir();
        auto get = [&](const std::string& res, const std::string& cache_name, std::vector<std::uint8_t>& body) -> bool {
            const auto cp = dir / cache_name;
            std::error_code ec;
            if (std::filesystem::exists(cp, ec)) {
                std::ifstream i(cp, std::ios::binary);
                body.assign(std::istreambuf_iterator<char>(i), {});
                if (!body.empty()) return true;
            }
            const auto resp = omsi::http::http_get(widen(std::string(kBase) + res));
            if (resp.status != 200 || resp.body.empty()) return false;
            body = resp.body;
            const auto tmp = cp.wstring() + L".part";
            {
                std::ofstream o(tmp, std::ios::binary);
                o.write(reinterpret_cast<const char*>(body.data()), static_cast<std::streamsize>(body.size()));
            }
            std::filesystem::rename(tmp, cp, ec);
            return true;
        };

        set_status("conectando con Google Earth...");
        // planetoid: the root bulk's epoch
        std::uint32_t root_epoch = 0;
        double planet_r = 6371010.0;
        {
            const auto resp = omsi::http::http_get(widen(std::string(kBase) + "PlanetoidMetadata"));
            if (resp.status != 200) {
                set_status("Google Earth no responde (HTTP " + std::to_string(resp.status) + ")");
                return;
            }
            Pb pb(resp.body.data(), resp.body.size());
            std::uint32_t f = 0, w = 0;
            while (pb.next(f, w)) {
                if (f == 1 && w == 2) {
                    Pb m = pb.bytes();
                    std::uint32_t g = 0, ww = 0;
                    while (m.next(g, ww)) {
                        if (g == 2 && ww == 0) root_epoch = static_cast<std::uint32_t>(m.varint());
                        else m.skip(ww);
                    }
                } else if (f == 2 && w == 5) {
                    planet_r = pb.f32();
                } else pb.skip(w);
            }
        }
        if (root_epoch == 0) {
            set_status("respuesta de Google Earth no reconocida");
            return;
        }

        std::map<std::string, std::unique_ptr<Bulk>> bulks;
        // bulk covering the octants right below `bp` (bp.size() a multiple of 4)
        std::function<Bulk*(const std::string&)> bulk_at = [&](const std::string& bp) -> Bulk* {
            if (const auto it = bulks.find(bp); it != bulks.end()) return it->second.get();
            std::uint32_t epoch = root_epoch;
            if (!bp.empty()) {
                Bulk* parent = bulk_at(bp.substr(0, bp.size() - 4));
                if (!parent) return bulks.emplace(bp, nullptr).first->second.get();
                const auto nit = parent->nodes.find(bp.substr(bp.size() - 4));
                if (nit == parent->nodes.end() || (nit->second.flags & kFlagLeaf))
                    return bulks.emplace(bp, nullptr).first->second.get();
                epoch = nit->second.has_bulk_epoch ? nit->second.bulk_epoch : parent->head_epoch;
            }
            std::vector<std::uint8_t> body;
            auto b = std::make_unique<Bulk>();
            b->path = bp;
            if (!get("BulkMetadata/pb=!1m2!1s" + bp + "!2u" + std::to_string(epoch),
                     "bulk_" + (bp.empty() ? std::string("root") : bp) + "_" + std::to_string(epoch) + ".bin", body) ||
                !parse_bulk(body, *b))
                b.reset();
            return bulks.emplace(bp, std::move(b)).first->second.get();
        };
        auto node_at = [&](const std::string& p, Bulk** owner) -> const Node* {
            const std::size_t bl = ((p.size() - 1) / 4) * 4;
            Bulk* b = bulk_at(p.substr(0, bl));
            if (!b) return nullptr;
            const auto it = b->nodes.find(p.substr(bl));
            if (it == b->nodes.end() || !it->second.has_obb) return nullptr;
            if (owner) *owner = b;
            return &it->second;
        };
        const double lat0 = r.lat * 0.017453292519943295, kx = 111320.0 * std::cos(lat0), ky = 110540.0;
        auto near_enough = [&](const Node& n) {
            const double la = std::atan2(n.c[2], std::sqrt(n.c[0] * n.c[0] + n.c[1] * n.c[1])) * 57.29577951308232;
            const double lo = std::atan2(n.c[1], n.c[0]) * 57.29577951308232;
            const double dx = (lo - r.lon) * kx, dy = (la - r.lat) * ky;
            return std::sqrt(dx * dx + dy * dy) <= r.radius_m + n.radius;
        };

        // breadth first down to the wanted level, only the nodes reaching the area
        struct Pick {
            std::string path;
            Bulk* bulk = nullptr;
            const Node* node = nullptr;
        };
        std::vector<Pick> picks;
        std::vector<std::string> frontier;
        for (char o = '0'; o <= '7'; ++o) frontier.emplace_back(1, o);
        while (!frontier.empty() && picks.size() < kMaxNodes) {
            if (gen != gen_.load()) return;
            set_status("buscando nodos: nivel " + std::to_string(frontier[0].size()) + ", " +
                       std::to_string(frontier.size()) + " en el area");
            std::vector<std::string> next;
            for (const auto& p : frontier) {
                Bulk* b = nullptr;
                const Node* n = node_at(p, &b);
                if (!n || !near_enough(*n)) continue;
                const bool has_data = !(n->flags & kFlagNoData);
                if (static_cast<int>(p.size()) >= r.level || (n->flags & kFlagLeaf)) {
                    if (has_data) picks.push_back({p, b, n});
                    continue;
                }
                // children that exist; none: this node is as fine as it gets here
                std::vector<std::string> kids;
                for (char o = '0'; o <= '7'; ++o) {
                    const std::string c = p + o;
                    if (node_at(c, nullptr)) kids.push_back(c);
                }
                if (kids.empty()) {
                    if (has_data) picks.push_back({p, b, n});
                } else {
                    next.insert(next.end(), kids.begin(), kids.end());
                }
            }
            frontier.swap(next);
        }
        if (picks.empty()) {
            set_status("Google no tiene 3D en esta zona");
            return;
        }

        // node data on 8 threads, handed over as they finish
        std::atomic<std::size_t> idx{0}, finished{0}, meshes{0};
        auto worker = [&]() {
            (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            for (std::size_t k = idx++; k < picks.size(); k = idx++) {
                if (gen != gen_.load()) return;
                const auto& pk = picks[k];
                std::string res = "NodeData/pb=!1m2!1s" + pk.path + "!2u" + std::to_string(pk.node->epoch) + "!2e1";
                if (pk.node->flags & kFlagImageryEpoch)
                    res += "!3u" + std::to_string(pk.node->has_imagery ? pk.node->imagery_epoch : pk.bulk->default_imagery);
                res += "!4b0";
                std::vector<std::uint8_t> body;
                std::vector<NodeMesh> got;
                if (get(res, "node_" + pk.path + "_" + std::to_string(pk.node->epoch) + ".bin", body))
                    decode_node(body, pk.path, dir, planet_r, got);
                ++finished;
                if (!got.empty() && gen == gen_.load()) {
                    meshes += got.size();
                    std::lock_guard<std::mutex> lk(mu_);
                    for (auto& g : got) ready_.push_back(std::move(g));
                }
            }
        };
        std::vector<std::thread> pool;
        for (int i = 0; i < 8; ++i) pool.emplace_back(worker);
        while (finished.load() < picks.size() && gen == gen_.load()) {
            set_status("bajando 3D " + std::to_string(finished.load()) + "/" + std::to_string(picks.size()));
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
        for (auto& t : pool) t.join();
        if (gen == gen_.load())
            set_status("Google 3D listo: " + std::to_string(meshes.load()) + " partes (nivel " + std::to_string(r.level) + ")");
        omsi::log::info("google3d done nodes=" + std::to_string(picks.size()) + " meshes=" + std::to_string(meshes.load()));
    } catch (const std::exception& e) {
        set_status(std::string("error: ") + e.what());
    }
}

} // namespace omsi::app::earth3d
