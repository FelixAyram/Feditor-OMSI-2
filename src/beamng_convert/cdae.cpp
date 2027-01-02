#include "beamng_convert/cdae.hpp"
#include "beamng_convert/common.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#undef near // (windows.h)
#undef far
#undef small

extern "C" {
std::size_t ZSTD_decompress(void* dst, std::size_t room, const void* src, std::size_t size);
unsigned ZSTD_isError(std::size_t code);
unsigned long long ZSTD_getFrameContentSize(const void* src, std::size_t size);
}

namespace omsi::beamng_map {
namespace {

struct Bad {};
using Bytes = std::vector<std::uint8_t>;

struct Pack { // one value of msgpack after another
    const std::uint8_t* p;
    const std::uint8_t* end;
    void need(std::size_t n) const {
        if (static_cast<std::size_t>(end - p) < n) throw Bad{};
    }
    std::uint64_t big(int n) {
        need(static_cast<std::size_t>(n));
        std::uint64_t v = 0;
        for (int i = 0; i < n; ++i) v = v << 8 | *p++;
        return v;
    }
    struct Value {
        enum { number, text, list, map, nothing } kind = nothing;
        double n = 0;
        const std::uint8_t* at = nullptr; // text and raw bytes
        std::size_t size = 0;             // of them, or how many follow
    };
    Value next() {
        const auto c = static_cast<std::uint8_t>(big(1));
        Value v;
        const auto num = [&](double d) { return v.kind = Value::number, v.n = d, v; };
        const auto raw = [&](std::size_t n) { return need(n), v.kind = Value::text, v.at = p, v.size = n, p += n, v; };
        const auto many = [&](bool m, std::size_t n) { return v.kind = m ? Value::map : Value::list, v.size = n, v; };
        if (c < 0x80) return num(c);
        if (c >= 0xe0) return num(static_cast<std::int8_t>(c));
        if (c < 0x90) return many(true, c & 15);
        if (c < 0xa0) return many(false, c & 15);
        if (c < 0xc0) return raw(c & 31);
        switch (c) {
        case 0xc0: return v;
        case 0xc2: return num(0);
        case 0xc3: return num(1);
        case 0xc4: case 0xd9: return raw(big(1));
        case 0xc5: case 0xda: return raw(big(2));
        case 0xc6: case 0xdb: return raw(big(4));
        case 0xca: return num(std::bit_cast<float>(static_cast<std::uint32_t>(big(4))));
        case 0xcb: return num(std::bit_cast<double>(big(8)));
        case 0xcc: return num(static_cast<double>(big(1)));
        case 0xcd: return num(static_cast<double>(big(2)));
        case 0xce: return num(static_cast<double>(big(4)));
        case 0xcf: return num(static_cast<double>(big(8)));
        case 0xd0: return num(static_cast<std::int8_t>(big(1)));
        case 0xd1: return num(static_cast<std::int16_t>(big(2)));
        case 0xd2: return num(static_cast<std::int32_t>(big(4)));
        case 0xd3: return num(static_cast<double>(static_cast<std::int64_t>(big(8))));
        case 0xdc: return many(false, big(2));
        case 0xdd: return many(false, big(4));
        case 0xde: return many(true, big(2));
        case 0xdf: return many(true, big(4));
        default: throw Bad{};
        }
    }
    double number() {
        const auto v = next();
        if (v.kind != Value::number) throw Bad{};
        return v.n;
    }
    int whole() { return static_cast<int>(number()); }
    std::string text() {
        const auto v = next();
        if (v.kind != Value::text) throw Bad{};
        return {reinterpret_cast<const char*>(v.at), v.size};
    }
    void skip(int depth = 0) {
        const auto v = next();
        if (depth > 16) throw Bad{};
        if (v.kind != Value::list && v.kind != Value::map) return;
        for (std::size_t i = 0; i < v.size * (v.kind == Value::map ? 2 : 1); ++i) skip(depth + 1);
    }
    void skip(std::initializer_list<int> counts) {
        for (const int n : counts)
            for (int i = 0; i < n; ++i) skip();
    }
    template <class T> std::vector<T> items(std::size_t each) { // how many, how big each one is, and their bytes
        const int n = whole(), size = whole();
        const auto v = next();
        if (v.kind != Value::text || n < 0 || size < 1 || static_cast<std::size_t>(n) * static_cast<std::size_t>(size) > v.size || (n && static_cast<std::size_t>(size) != each)) throw Bad{};
        std::vector<T> o(static_cast<std::size_t>(n) * each / sizeof(T));
        if (!o.empty()) std::memcpy(o.data(), v.at, o.size() * sizeof(T));
        return o;
    }
};

struct Mesh {
    int type = 4, parent = -1, per_frame = 0;
    std::vector<float> v, uv, n;
    std::vector<std::uint8_t> colour;
    std::vector<std::int32_t> regions, index;
};

Bytes unpacked(const std::uint8_t* p, std::size_t size) {
    const auto want = ZSTD_getFrameContentSize(p, size);
    constexpr std::size_t most = std::size_t(1) << 29;
    std::size_t room = want < most ? static_cast<std::size_t>(want) : (std::min)(most, size * 8);
    if (want >= most && want < ~0ull - 1) throw Bad{};
    for (;; room *= 2) { // (a frame need not say how big it is)
        if (room > most) throw Bad{};
        Bytes o(room);
        const auto got = ZSTD_decompress(o.data(), o.size(), p, size);
        if (!ZSTD_isError(got)) return o.resize(got), o;
        if (want < most) throw Bad{};
    }
}

bng::DaeShape shape_from(Pack b) {
    b.skip({4, 2}); // sizes, centre and box (each one value)
    const auto nodes = b.items<std::int32_t>(20), objects = b.items<std::int32_t>(24);
    const auto first_node = b.items<std::int32_t>(4), first_object = b.items<std::int32_t>(4), node_count = b.items<std::int32_t>(4), object_count = b.items<std::int32_t>(4);
    const auto turns = b.items<std::int16_t>(8);
    const auto moves = b.items<float>(12);
    for (int i = 0; i < 10; ++i) b.skip({3}); // what moves
    const auto details = b.items<std::int32_t>(52);
    std::vector<std::string> names(static_cast<std::size_t>((std::clamp)(b.whole(), 0, 1000000)));
    for (auto& n : names) n = b.text();
    std::vector<Mesh> meshes(static_cast<std::size_t>((std::clamp)(b.whole(), 0, 1000000)));
    for (auto& m : meshes) {
        m.type = b.whole();
        if (m.type == 4) continue;
        if (m.type != 0) throw Bad{}; // (with a skeleton: no scenery)
        b.skip({2});
        m.parent = b.whole();
        b.skip({3});
        m.v = b.items<float>(12), m.uv = b.items<float>(8);
        b.skip({3});
        m.colour = b.items<std::uint8_t>(4);
        m.n = b.items<float>(12);
        b.skip({3});
        m.regions = b.items<std::int32_t>(12), m.index = b.items<std::int32_t>(4);
        b.skip({3});
        m.per_frame = b.whole();
        b.skip({1});
    }
    const int sequences = b.whole();
    if (sequences < 0 || sequences > 10000) throw Bad{};
    for (int i = 0; i < sequences; ++i) b.skip({15, 6});
    std::vector<std::string> materials(static_cast<std::size_t>((std::clamp)(b.whole(), 0, 100000)));
    for (auto& m : materials) m = b.text(), b.skip({6});

    // where each node is
    const std::size_t count = nodes.size() / 5;
    struct Pose {
        double r[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        V3 t;
    };
    const auto pose = [&](int at) {
        Pose all;
        for (std::size_t depth = 0; at >= 0 && static_cast<std::size_t>(at) < count && depth <= count; ++depth, at = nodes[static_cast<std::size_t>(at) * 5 + 1]) {
            const auto i = static_cast<std::size_t>(at);
            Pose p, o;
            if (turns.size() >= (i + 1) * 4) { // (its w is the other way round)
                double x = turns[i * 4], y = turns[i * 4 + 1], z = turns[i * 4 + 2], w = -turns[i * 4 + 3];
                if (const double l = std::sqrt(x * x + y * y + z * z + w * w); l > 1) {
                    x /= l, y /= l, z /= l, w /= l;
                    const double r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
                    std::copy(r, r + 9, p.r);
                }
            }
            if (moves.size() >= (i + 1) * 3) p.t = {moves[i * 3], moves[i * 3 + 1], moves[i * 3 + 2]};
            for (int a = 0; a < 3; ++a)
                for (int c = 0; c < 3; ++c) o.r[a * 3 + c] = p.r[a * 3] * all.r[c] + p.r[a * 3 + 1] * all.r[3 + c] + p.r[a * 3 + 2] * all.r[6 + c];
            o.t = V3{p.r[0] * all.t.x + p.r[1] * all.t.y + p.r[2] * all.t.z, p.r[3] * all.t.x + p.r[4] * all.t.y + p.r[5] * all.t.z, p.r[6] * all.t.x + p.r[7] * all.t.y + p.r[8] * all.t.z} + p.t;
            all = o;
        }
        return all;
    };

    bng::DaeShape shape;
    for (std::size_t d = 0; d + 13 <= details.size(); d += 13) {
        const int sub = details[d + 1], which = details[d + 2];
        const float size = std::bit_cast<float>(details[d + 3]);
        if (sub < 0 || static_cast<std::size_t>(sub) >= first_object.size() || static_cast<std::size_t>(sub) >= object_count.size() || which < 0 || size < 0) continue; // (pictures of it, what it is hit by)
        bng::DaeLod lod;
        lod.detail_size = static_cast<int>(size);
        for (int i = first_object[static_cast<std::size_t>(sub)], n = 0; n < object_count[static_cast<std::size_t>(sub)]; ++i, ++n) {
            if (i < 0 || (static_cast<std::size_t>(i) + 1) * 6 > objects.size()) break;
            const auto* o = &objects[static_cast<std::size_t>(i) * 6];
            if (which >= o[1] || o[2] < 0 || static_cast<std::size_t>(o[2]) + static_cast<std::size_t>(which) >= meshes.size()) continue;
            const Mesh& m = meshes[static_cast<std::size_t>(o[2] + which)];
            const Mesh& of = m.v.empty() && m.parent >= 0 && static_cast<std::size_t>(m.parent) < meshes.size() ? meshes[static_cast<std::size_t>(m.parent)] : m;
            const std::size_t verts = of.v.size() / 3;
            if (!verts || m.type == 4) continue;
            const Pose at = pose(o[3]);
            const auto put = [&](const V3& p, bool place) { return V3{at.r[0] * p.x + at.r[1] * p.y + at.r[2] * p.z, at.r[3] * p.x + at.r[4] * p.y + at.r[5] * p.z, at.r[6] * p.x + at.r[7] * p.y + at.r[8] * p.z} + (place ? at.t : V3{}); };
            for (std::size_t r = 0; r + 3 <= m.regions.size(); r += 3) {
                const auto info = static_cast<std::uint32_t>(m.regions[r + 2]);
                const std::int64_t start = m.regions[r], len = m.regions[r + 1];
                if (start < 0 || len < 3 || start + len > static_cast<std::int64_t>(m.index.size())) continue;
                bng::DaeSubmesh s;
                const auto mat = static_cast<std::size_t>(info & 0x0FFFFFFFu);
                if (!(info & 0x10000000u) && mat < materials.size()) s.material = materials[mat];
                std::vector<int> have(verts, -1);
                const auto corner = [&](std::int32_t v) {
                    int& k = have[static_cast<std::size_t>(v)];
                    if (k >= 0) return static_cast<std::uint32_t>(k);
                    k = static_cast<int>(s.vertices.size());
                    const auto q = static_cast<std::size_t>(v);
                    bng::DaeVertex x{};
                    const V3 p = put({of.v[q * 3], of.v[q * 3 + 1], of.v[q * 3 + 2]}, true);
                    x.pos[0] = static_cast<float>(p.x), x.pos[1] = static_cast<float>(p.y), x.pos[2] = static_cast<float>(p.z);
                    if (of.n.size() >= (q + 1) * 3) {
                        const V3 n = put({of.n[q * 3], of.n[q * 3 + 1], of.n[q * 3 + 2]}, false);
                        x.normal[0] = static_cast<float>(n.x), x.normal[1] = static_cast<float>(n.y), x.normal[2] = static_cast<float>(n.z);
                    }
                    if (of.uv.size() >= (q + 1) * 2) x.uv0[0] = of.uv[q * 2], x.uv0[1] = of.uv[q * 2 + 1];
                    x.color = 0xFFFFFFFFu;
                    if (of.colour.size() >= (q + 1) * 4) std::memcpy(&x.color, &of.colour[q * 4], 4);
                    s.vertices.push_back(x);
                    return static_cast<std::uint32_t>(k);
                };
                const auto face = [&](std::int32_t a, std::int32_t b2, std::int32_t c) {
                    for (const auto v : {a, b2, c})
                        if (v < 0 || static_cast<std::size_t>(v) >= verts) return;
                    if (a == b2 || b2 == c || a == c) return;
                    for (const auto v : {a, c, b2}) s.indices.push_back(corner(v)); // (its faces run with the clock)
                };
                const auto* q = &m.index[static_cast<std::size_t>(start)];
                const auto kind = info >> 30;
                if (kind == 0)
                    for (std::int64_t k = 0; k + 2 < len; k += 3) face(q[k], q[k + 1], q[k + 2]);
                else
                    for (std::int64_t k = 0; k + 2 < len; ++k) kind == 2 ? face(q[0], q[k + 1], q[k + 2]) : k % 2 ? face(q[k + 1], q[k], q[k + 2]) : face(q[k], q[k + 1], q[k + 2]);
                // its normals have the last word on which side is out; without any they come from the faces
                double same = 0;
                const auto pos = [&](std::uint32_t v) { return V3{s.vertices[v].pos[0], s.vertices[v].pos[1], s.vertices[v].pos[2]}; };
                const bool bare = of.n.empty();
                for (std::size_t k = 0; k + 2 < s.indices.size(); k += 3) {
                    const V3 n = cross(pos(s.indices[k + 1]) - pos(s.indices[k]), pos(s.indices[k + 2]) - pos(s.indices[k]));
                    if (bare)
                        for (std::size_t j = 0; j < 3; ++j) {
                            auto* x = s.vertices[s.indices[k + j]].normal;
                            x[0] += static_cast<float>(n.x), x[1] += static_cast<float>(n.y), x[2] += static_cast<float>(n.z);
                        }
                    else {
                        const auto* x = s.vertices[s.indices[k]].normal;
                        same += dot(n, {x[0], x[1], x[2]}) > 0 ? 1 : -1;
                    }
                }
                if (same < 0)
                    for (std::size_t k = 0; k + 2 < s.indices.size(); k += 3) std::swap(s.indices[k + 1], s.indices[k + 2]);
                for (auto& x : s.vertices) {
                    const double l = length({x.normal[0], x.normal[1], x.normal[2]});
                    for (float& c : x.normal) c = l > 1e-12 ? static_cast<float>(c / l) : 0.f;
                }
                if (!s.indices.empty()) lod.submeshes.push_back(std::move(s));
            }
        }
        if (!lod.submeshes.empty()) shape.lods.push_back(std::move(lod));
    }
    std::stable_sort(shape.lods.begin(), shape.lods.end(), [](const auto& a, const auto& c) { return a.detail_size > c.detail_size; });
    return shape;
}
} // namespace

std::optional<bng::DaeShape> read_cdae(const Bytes& f) {
    try {
        if (f.size() < 8 || f[0] != 31 || f[1] != 0) return std::nullopt;
        std::uint32_t head = 0;
        std::memcpy(&head, f.data() + 4, 4);
        if (head > f.size() - 8) return std::nullopt;
        Pack h{f.data() + 8, f.data() + 8 + head};
        const auto m = h.next();
        if (m.kind != Pack::Value::map) return std::nullopt;
        bool packed = false;
        for (std::size_t i = 0; i < m.size; ++i)
            if (h.text() == "compression") packed = h.number() != 0;
            else h.skip();
        const auto* body = f.data() + 8 + head;
        const std::size_t size = f.size() - 8 - head;
        Bytes open;
        if (packed) open = unpacked(body, size), body = open.data();
        auto s = shape_from({body, body + (packed ? open.size() : size)});
        if (s.lods.empty()) return std::nullopt;
        return s;
    } catch (const Bad&) {
        return std::nullopt;
    } catch (const std::exception&) { // (no room)
        return std::nullopt;
    }
}

} // namespace omsi::beamng_map
