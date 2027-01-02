// .pmd, .pmg, .mat, .tobj and .ppd as ConverterPIX (mwl4, LGPL-3.0) and maps (truckermudgeon, GPL-3.0) describe them; the text
// files for the conversion tools as SCS's own Blender Tools (GPL-2.0 or later) write them.
#include "ets2/model.hpp"

#include "ets2/sector.hpp"
#include "omsi/o3d_format.hpp"
#include "omsi/o3d_writer.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {
namespace {

std::string folder_of(const std::string& p) {
    const auto c = p.rfind('/');
    return c == std::string::npos ? std::string() : p.substr(0, c);
}
std::string beside(const std::string& file, const std::string& ref) { return clean_path(!ref.empty() && ref[0] == '/' ? ref : folder_of(file) + "/" + ref); }
std::string other_ending(const std::string& p, const char* e) { return p.substr(0, p.rfind('.')) + e; }

struct Pmg {
    int version = 0;
    i32 pieces = 0, at = 0;
    V3 lo, hi;
};
Pmg head(Reader& r) {
    Pmg g;
    g.version = r.get<u8>();
    if (r.get<u8>() != 'g' || r.get<u8>() != 'm' || r.get<u8>() != 'P' || g.version < 0x13 || g.version > 0x15) throw std::runtime_error("pmg");
    g.pieces = r.get<i32>();
    r.skip(g.version == 0x13 ? 12u : 16u);
    if (g.version == 0x15) r.skip(8);
    r.skip(16);
    g.lo = r.f3();
    g.hi = r.f3();
    r.skip(12); // bones, parts, locators
    g.at = r.get<i32>();
    return g;
}

// the .tobj a .mat names first (its base colour) and whether the picture's alpha cuts it out
std::pair<std::string, bool> base_texture(Files& f, const std::string& mat) {
    const auto s = f.read(mat);
    if (!s) return {};
    const std::string t = lower(*s);
    bool alpha = false;
    for (const char* k : {".a\"", ".a.", ".alpha", ".over\"", ".over."}) alpha = alpha || t.find(k) < t.find('{');
    for (std::size_t i = 0; (i = t.find(".tobj\"", i)) != std::string::npos; ++i) {
        const auto a = t.rfind('"', i);
        if (a != std::string::npos) return {beside(mat, t.substr(a + 1, i + 5 - a - 1)), alpha};
    }
    return {std::string(), alpha};
}

} // namespace

void Mesh::measure() {
    bool any = false;
    for (const Point& q : points) {
        const V3 v{q.p[0], q.p[1], q.p[2]};
        lo = any ? V3{std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)} : v;
        hi = any ? V3{std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)} : v;
        any = true;
    }
}

bool read_size(Files& f, const std::string& pmd, V3& lo, V3& hi) {
    const auto s = f.read(other_ending(pmd, ".pmg"));
    if (!s) return false;
    try {
        Reader r(*s);
        const Pmg g = head(r);
        lo = g.lo;
        hi = g.hi;
    } catch (const std::exception&) {
        return false;
    }
    const V3 d = hi - lo;
    return d.x >= 0 && d.y >= 0 && d.z >= 0 && d.x < 5000 && d.y < 5000 && d.z < 5000;
}

bool read_model(Files& f, const std::string& pmd, u64 look, Mesh& m) {
    const auto s = f.read(other_ending(pmd, ".pmg"));
    if (!s) return false;
    try {
        Reader r(*s);
        const Pmg g = head(r);
        if (g.pieces < 0 || g.pieces > 10000 || g.at < 0) return false;
        int most = 0;
        for (i32 i = 0; i < g.pieces; ++i) {
            r.seek(static_cast<u64>(g.at) + static_cast<u64>(i) * (g.version == 0x13 ? 104u : 100u));
            const i32 edges = r.get<i32>(), verts = r.get<i32>();
            r.skip(4);
            const i32 uvs = r.get<i32>();
            if (g.version == 0x13) r.skip(4);
            const i32 mat = r.get<i32>();
            r.skip(g.version == 0x13 ? 40u : 44u); // the box round it, and its bones
            if (g.version == 0x13) {}
            i32 o[9];
            for (i32& q : o) q = r.get<i32>();
            // position, normal, texture, colour, factor, tangent, then bones and faces (or faces first in the older ones)
            const i32 pos = o[0], nor = o[1], tex = o[2], col = o[3], fac = o[4], tan = o[5];
            const bool faces_first = g.version != 0x15;
            const i32 bones = faces_first ? o[7] : o[6], tri = faces_first ? o[6] : o[8];
            if (edges < 0 || verts < 0 || uvs < 0 || uvs > 10 || pos < 0 || tri < 0 || edges > 30000000) return false;
            std::size_t step = 12;
            if (nor != -1) step += 12;
            if (tan != -1) step += 16;
            if (tex != -1 && g.version != 0x13) step += 8 * static_cast<std::size_t>(uvs);
            if (col != -1) step += 4;
            if (fac != -1) step += 4;
            if (bones != -1 && g.version != 0x13) step += 8;
            if (static_cast<u64>(verts) * step > r.size()) return false;
            const u32 base = static_cast<u32>(m.points.size());
            for (i32 k = 0; k < verts; ++k) {
                Mesh::Point p;
                const u64 off = static_cast<u64>(k) * step;
                r.seek(static_cast<u64>(pos) + off);
                for (float& q : p.p) q = r.get<float>();
                if (nor >= 0) {
                    r.seek(static_cast<u64>(nor) + off);
                    for (float& q : p.n) q = r.get<float>();
                }
                if (tex >= 0) {
                    r.seek(static_cast<u64>(tex) + (g.version == 0x13 ? static_cast<u64>(k) * 8 * static_cast<u64>(uvs) : off));
                    for (float& q : p.uv) q = r.get<float>();
                }
                for (const float q : p.p)
                    if (!std::isfinite(q)) return false;
                m.points.push_back(p);
            }
            r.seek(static_cast<u64>(tri));
            for (i32 k = 0; k + 2 < edges; k += 3) {
                const u16 a = r.get<u16>(), b = r.get<u16>(), c = r.get<u16>();
                if (a >= verts || b >= verts || c >= verts) return false;
                m.faces.push_back({base + a, base + b, base + c, std::max(0, mat)});
            }
            most = std::max(most, mat);
        }
        m.mats.resize(static_cast<std::size_t>(std::clamp(most, 0, 1000)) + 1);
        for (auto& q : m.faces) q.mat = std::min(q.mat, static_cast<int>(m.mats.size()) - 1);
        if (const auto d = f.read(pmd)) {
            Reader q(*d);
            if (q.get<u32>() == 4) {
                const u32 mats = q.get<u32>(), looks = q.get<u32>();
                q.seek(36);
                const u32 at_look = q.get<u32>();
                q.seek(56);
                const u32 at_mat = q.get<u32>();
                u32 which = 0;
                for (u32 k = 0; k < looks && k < 1000; ++k) {
                    q.seek(at_look + static_cast<u64>(k) * 8);
                    if (q.get<u64>() == look) which = k;
                }
                for (u32 k = 0; k < mats && k < m.mats.size(); ++k) {
                    q.seek(at_mat + (static_cast<u64>(which) * mats + k) * 4);
                    const u32 o = q.get<u32>();
                    if (o >= d->size()) continue;
                    std::string path = d->substr(o, 400);
                    path.resize(std::min(path.size(), path.find('\0')));
                    const auto [tex, alpha] = base_texture(f, beside(pmd, path));
                    m.mats[k].texture = tex;
                    m.mats[k].alpha = alpha;
                }
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    m.measure();
    return !m.faces.empty();
}

Picture read_picture(Files& f, const std::string& tobj) {
    Picture out;
    if (tobj.empty()) return out;
    bool game = false;
    if (const auto p = f.texture(tobj, &game)) {
        out.game = game;
        const u32 d = p->dxgi;
        if (p->pixels.empty()) return out;
        Writer w; // a .dds with the newer header only where the old one has no name for it
        const char* four = d >= 70 && d <= 72 ? "DXT1" : d >= 73 && d <= 75 ? "DXT3" : d >= 76 && d <= 78 ? "DXT5" : nullptr;
        if (!four) return out;
        const u32 block = d <= 72 ? 8 : 16;
        w.out = "DDS ";
        for (const u32 v : {124u, 0xa1007u, p->height, p->width, (p->width + 3) / 4 * ((p->height + 3) / 4) * block, 0u, p->mips}) w.put(v);
        w.zeros(44);
        w.put(u32(32));
        w.put(u32(4));
        w.out += four;
        w.zeros(20);
        w.put(u32(0x401008));
        w.zeros(16);
        w.out += p->pixels;
        out.bytes = w.out;
        out.ending = ".dds";
        return out;
    }
    const auto t = f.read(tobj, &game);
    if (!t) return out;
    std::string pic;
    for (const char* e : {".dds", ".tga", ".png"}) {
        const auto i = lower(*t).find(e);
        if (i == std::string::npos) continue;
        std::size_t a = i;
        while (a > 0 && static_cast<u8>((*t)[a - 1]) > 32 && (*t)[a - 1] != '"') --a;
        pic = t->substr(a, i + 4 - a);
        out.ending = e;
        break;
    }
    if (pic.empty()) return out;
    if (auto b = f.read(beside(tobj, pic), &out.game)) out.bytes = std::move(*b);
    out.game = out.game || game;
    return out;
}

bool read_crossing(const std::string& s, Crossing& x) {
    try {
        Reader r(s);
        const u32 v = r.get<u32>();
        if (v < 0x15 || v > 0x19) return false;
        u32 n[11];
        for (u32& q : n) q = r.get<u32>();
        u32 at[4];
        for (u32& q : at) q = r.get<u32>(); // arms, curves, signs, lights
        if (n[0] > 64 || n[1] > 4096 || n[3] > 4096) return false;
        r.seek(at[0]);
        for (u32 i = 0; i < n[0]; ++i) {
            r.skip(16);
            Crossing::Arm a;
            a.pos = r.f3();
            a.dir = r.f3();
            r.skip(64);
            x.arms.push_back(a);
        }
        // a curve was 4 bytes shorter, or more, before 0x19: told by what comes after it
        const std::size_t size = 132;
        r.seek(at[1]);
        if (n[1] && at[2] > at[1] && (at[2] - at[1]) / n[1] < size) return false;
        for (u32 i = 0; i < n[1]; ++i) {
            Crossing::Curve c;
            r.skip(16);
            c.a = r.f3();
            c.b = r.f3();
            for (Quat* q : {&c.ra, &c.rb}) {
                q->w = r.get<float>();
                q->x = r.get<float>();
                q->y = r.get<float>();
                q->z = r.get<float>();
            }
            c.length = r.get<float>();
            i32 link[8];
            for (i32& q : link) q = r.get<i32>();
            r.skip(8);
            for (int k = 0; k < 8; ++k)
                if (link[k] >= 0 && static_cast<u32>(link[k]) < n[1]) (k < 4 ? c.next : c.prev).push_back(link[k]);
            c.light = r.get<i32>();
            r.skip(12);
            if (!std::isfinite(c.length) || c.length > 2000) return false;
            x.curves.push_back(c);
        }
        r.seek(at[3]);
        for (u32 i = 0; i < n[3]; ++i) {
            Crossing::Light l;
            l.pos = r.f3();
            l.rot.w = r.get<float>();
            l.rot.x = r.get<float>();
            l.rot.y = r.get<float>();
            l.rot.z = r.get<float>();
            l.type = r.get<u32>();
            l.id = r.get<u32>();
            for (double& q : l.times) q = r.get<float>();
            l.offset = r.get<float>();
            r.skip(8 + (v >= 0x19 ? 20u : 4u));
            x.lights.push_back(l);
        }
    } catch (const std::exception&) {
        return false;
    }
    return !x.arms.empty();
}

bool read_o3d(const std::filesystem::path& p, Mesh& m, bool& locked) {
    using namespace o3d;
    std::string s;
    if (!read_disk(p, s)) return false;
    bool turned = false; // written with its axes as Blender's exporter does: y up
    try {
        Reader r(s);
        if (r.get<u16>() != kMagic) return false;
        const u8 v = r.get<u8>();
        if (v > 7) return false;
        bool wide = false;
        if (v >= 3) wide = (r.get<u8>() & 1) != 0;
        if (v >= 4 && r.get<u32>() != kNoEncryption) {
            locked = true;
            return false;
        }
        const auto many = [&] { return v > 3 ? r.get<u32>() : r.get<u16>(); };
        while (r.left()) {
            const u8 tag = r.get<u8>();
            if (tag == kChunkVertices) {
                const u32 n = many();
                if (static_cast<u64>(n) * sizeof(Vertex) > r.left()) return false;
                for (u32 i = 0; i < n; ++i) {
                    const auto q = r.get<Vertex>();
                    Mesh::Point t;
                    std::memcpy(t.p, q.position, 12);
                    std::memcpy(t.n, q.normal, 12);
                    std::memcpy(t.uv, q.uv, 8);
                    m.points.push_back(t);
                }
            } else if (tag == kChunkTriangles) {
                const u32 n = many();
                for (u32 i = 0; i < n; ++i) {
                    if (wide) {
                        const auto q = r.get<TriangleU32>();
                        m.faces.push_back({q.i0, q.i1, q.i2, q.material});
                    } else {
                        const auto q = r.get<TriangleU16>();
                        m.faces.push_back({q.i0, q.i1, q.i2, q.material});
                    }
                }
            } else if (tag == kChunkMaterials) {
                const u16 n = r.get<u16>();
                for (u16 i = 0; i < n; ++i) {
                    const auto q = r.get<MaterialFixed>();
                    Mesh::Mat t;
                    for (int c = 0; c < 3; ++c) t.rgb[c] = std::isfinite(q.diffuse[c]) ? q.diffuse[c] : 1.f;
                    for (u8 k = r.get<u8>(); k > 0; --k) t.texture += r.get<char>();
                    m.mats.push_back(t);
                }
            } else if (tag == kChunkBones) {
                const u16 n = r.get<u16>();
                for (u16 i = 0; i < n; ++i) {
                    r.skip(r.get<u8>());
                    r.skip(static_cast<u64>(r.get<u16>()) * (wide ? 8u : 6u));
                }
            } else if (tag == kChunkTransform) {
                r.skip(sizeof(TransformBlock));
                turned = true;
            } else {
                return false;
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    if (m.mats.empty()) m.mats.emplace_back();
    for (auto& q : m.points) { // OMSI's x right, y ahead, z up
        for (float* v : {q.p, q.n}) {
            const float ahead = turned ? v[2] : v[1], up = turned ? v[1] : v[2];
            v[1] = up;
            v[2] = -ahead;
        }
        for (const float c : q.p)
            if (!std::isfinite(c)) return false;
    }
    double same = 0; // whether its faces go round as its normals say: files of either hand are about
    for (auto& f : m.faces) {
        if (f.a >= m.points.size() || f.b >= m.points.size() || f.c >= m.points.size()) return false;
        if (static_cast<std::size_t>(f.mat) >= m.mats.size()) f.mat = 0;
        const auto at = [&](u32 i) { return V3{m.points[i].p[0], m.points[i].p[1], m.points[i].p[2]}; };
        const auto& n = m.points[f.a].n;
        same += dot(cross(at(f.b) - at(f.a), at(f.c) - at(f.a)), {n[0], n[1], n[2]}) > 0 ? 1 : -1;
    }
    if (std::abs(same) < 0.3 * static_cast<double>(m.faces.size()) ? turned : same > 0)
        for (auto& f : m.faces) std::swap(f.b, f.c);
    m.measure();
    return !m.faces.empty();
}

bool write_o3d(const std::filesystem::path& p, const Mesh& m) {
    o3d::WritableMesh w;
    for (const auto& q : m.points) {
        o3d::Vertex v{};
        std::memcpy(v.position, q.p, 12);
        std::memcpy(v.normal, q.n, 12);
        std::memcpy(v.uv, q.uv, 8);
        for (float* k : {v.position, v.normal}) {
            const float back = k[2];
            k[2] = k[1];
            k[1] = -back;
        }
        w.vertices.push_back(v);
    }
    for (const auto& f : m.faces) {
        o3d::TriangleU32 t{};
        t.i0 = f.a, t.i1 = f.b, t.i2 = f.c;
        t.material = static_cast<u16>(f.mat);
        w.triangles.push_back(t);
    }
    for (const auto& q : m.mats) {
        o3d::Material t;
        for (int c = 0; c < 3; ++c) t.fixed.diffuse[c] = q.rgb[c], t.fixed.specular[c] = 0.05f;
        t.fixed.diffuse[3] = 1;
        t.fixed.power = 10;
        t.texture = q.texture;
        w.materials.push_back(t);
    }
    w.z_up = true;
    return o3d::write_o3d_file(p, w);
}

// ---- for the conversion tools

static void hex(std::string& o, double v) {
    const float f = static_cast<float>(v);
    u32 b;
    std::memcpy(&b, &f, 4);
    char t[16];
    std::snprintf(t, sizeof t, "  &%08x", b);
    o += t;
}

bool write_mid(const std::filesystem::path& stem, const Mesh& m, Solid solid) {
    const std::string name = path_utf8(stem.filename());
    // a piece for each material, of no more points than a u16 counts
    struct Piece {
        int mat;
        std::vector<u32> points;
        std::vector<std::array<u32, 3>> faces;
    };
    std::vector<Piece> pieces;
    for (int k = 0; k < static_cast<int>(m.mats.size()); ++k) {
        std::map<u32, u32> at;
        bool open = false;
        for (const auto& f : m.faces) {
            if (f.mat != k) continue;
            if (!open || pieces.back().points.size() > 65000) {
                pieces.push_back({k, {}, {}});
                at.clear();
                open = true;
            }
            Piece& p = pieces.back();
            std::array<u32, 3> t{};
            const u32 c[3] = {f.a, f.b, f.c};
            for (std::size_t i = 0; i < 3; ++i) {
                const auto [it, fresh] = at.emplace(c[i], static_cast<u32>(p.points.size()));
                if (fresh) p.points.push_back(c[i]);
                t[i] = it->second;
            }
            p.faces.push_back(t);
        }
    }
    if (pieces.empty()) return false;
    std::vector<int> used; // the materials that have a piece, in order
    for (const auto& p : pieces)
        if (used.empty() || used.back() != p.mat) used.push_back(p.mat);
    const auto index = [&](int mat) { return static_cast<int>(std::find(used.begin(), used.end(), mat) - used.begin()); };
    std::size_t nv = 0, nf = 0;
    for (const auto& p : pieces) nv += p.points.size(), nf += p.faces.size();
    const auto str = [](auto v) { return std::to_string(v); };
    const auto header = [&](int version, const char* type) { return "Header {\n    FormatVersion: " + str(version) + "\n    Source: \"Feditor\"\n    Type: \"" + type + "\"\n    Name: \"" + name + "\"\n}\n"; };
    const auto alias = [](int k) { return "mat_" + std::to_string(k); };
    const auto streams = [&](std::string& o, const Piece& p) {
        const auto stream = [&](const char* format, const char* tag, const char* more, auto&& put) {
            o += std::string("    Stream {\n        Format: ") + format + "\n        Tag: \"" + tag + "\"\n" + more;
            for (std::size_t i = 0; i < p.points.size(); ++i) {
                o += "        " + str(i) + " (";
                put(m.points[p.points[i]]);
                o += " )\n";
            }
            o += "    }\n";
        };
        stream("FLOAT3", "_POSITION", "", [&](const Mesh::Point& q) { for (const float c : q.p) hex(o, c); });
        {
            stream("FLOAT3", "_NORMAL", "", [&](const Mesh::Point& q) {
                const V3 n = unit({q.n[0], q.n[1], q.n[2]});
                if (length(n) < 0.5) hex(o, 0), hex(o, 1), hex(o, 0);
                else hex(o, n.x), hex(o, n.y), hex(o, n.z);
            });
            stream("FLOAT2", "_UV0", "        AliasCount: 1\n        Aliases: \"_UV0\"\n", [&](const Mesh::Point& q) { hex(o, q.uv[0]), hex(o, q.uv[1]); });
            stream("FLOAT4", "_RGBA", "", [&](const Mesh::Point&) { for (int c = 0; c < 4; ++c) hex(o, 1); });
        }
        o += "    Triangles {\n";
        for (std::size_t i = 0; i < p.faces.size(); ++i) o += "        " + str(i) + " ( " + str(p.faces[i][0]) + " " + str(p.faces[i][1]) + " " + str(p.faces[i][2]) + " )\n";
        o += "    }\n}\n";
    };
    const auto part = [&] {
        std::string o = "Part {\n    Name: \"defaultpart\"\n    PieceCount: " + str(pieces.size()) + "\n    LocatorCount: 0\n    Pieces:";
        for (std::size_t i = 0; i < pieces.size(); ++i) o += " " + str(i);
        return o + "\n    Locators:\n}\n";
    };
    const auto counts = [&](std::size_t mats) {
        return "Global {\n    VertexCount: " + str(nv) + "\n    TriangleCount: " + str(nf) + "\n    MaterialCount: " + str(mats) + "\n    PieceCount: " + str(pieces.size()) + "\n    PartCount: 1\n";
    };
    const auto save = [](std::filesystem::path p, const char* e, const std::string& s) { return write_disk(p.concat(e), s); };

    std::string o = header(5, "Model") + counts(used.size()) + "    BoneCount: 0\n    LocatorCount: 0\n    Skeleton: \"" + name + ".pis\"\n}\n";
    for (const int k : used) o += "Material {\n    Alias: \"" + alias(k) + "\"\n    Effect: \"" + (m.mats[static_cast<std::size_t>(k)].alpha ? "eut2.dif.a" : "eut2.dif") + "\"\n}\n";
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        o += "Piece {\n    Index: " + str(i) + "\n    Material: " + str(index(pieces[i].mat)) + "\n    VertexCount: " + str(pieces[i].points.size()) + "\n    TriangleCount: " + str(pieces[i].faces.size()) + "\n    StreamCount: 4\n";
        streams(o, pieces[i]);
    }
    if (!save(stem, ".pim", o + part())) return false;

    o = header(1, "Trait") + "Global {\n    LookCount: 1\n    VariantCount: 1\n    PartCount: 1\n    MaterialCount: " + str(used.size()) + "\n}\nLook {\n    Name: \"default\"\n";
    for (const int k : used) {
        const auto& q = m.mats[static_cast<std::size_t>(k)];
        char c[96];
        std::snprintf(c, sizeof c, "( %.4f %.4f %.4f )", q.rgb[0], q.rgb[1], q.rgb[2]);
        const auto value = [&](const char* f, const char* t, const std::string& v) { o += std::string("        Attribute {\n            Format: ") + f + "\n            Tag: \"" + t + "\"\n            Value: " + v + "\n        }\n"; };
        o += "    Material {\n        Alias: \"" + alias(k) + "\"\n        Effect: \"" + (q.alpha ? "eut2.dif.a" : "eut2.dif") + "\"\n        Flags: 0\n        AttributeCount: 5\n        TextureCount: 1\n";
        value("FLOAT3", "diffuse", c);
        value("FLOAT3", "specular", "( 0.0 0.0 0.0 )");
        value("FLOAT", "shininess", "( 5.0 )");
        value("FLOAT", "add_ambient", "( 0.0 )");
        value("FLOAT", "reflection", "( 0.0 )");
        o += "        Texture {\n            Tag: \"texture[0]:texture_base\"\n            Value: \"" + q.texture + "\"\n        }\n    }\n";
    }
    o += "}\nVariant {\n    Name: \"default\"\n    Part {\n        Name: \"defaultpart\"\n        AttributeCount: 1\n        Attribute {\n            Format: INT\n            Tag: \"visible\"\n            Value: ( 1 )\n        }\n    }\n}\n";
    if (!save(stem, ".pit", o)) return false;
    if (solid == Solid::No) return true;

    // What one runs into: the tools take boxes and convex pieces, not any mesh. A box round it; or, to drive on it, each of its
    // faces that looks up as a slab of its own.
    o = header(2, "Collision");
    std::string locators, slabs;
    std::size_t n = 0;
    const auto locator = [&](const char* type, const V3& at, const std::string& more) {
        locators += "Locator {\n    Name: \"cl" + str(n) + "\"\n    Index: " + str(n) + "\n    Position: (";
        hex(locators, at.x), hex(locators, at.y), hex(locators, at.z);
        locators += " )\n    Rotation: (";
        hex(locators, 1), hex(locators, 0), hex(locators, 0), hex(locators, 0);
        locators += " )\n    Alias: \"\"\n    Weight: &3f800000\n    Type: \"" + std::string(type) + "\"\n" + more + "}\n";
        ++n;
    };
    if (solid == Solid::Box) {
        std::string size = "    Parameters: (";
        const V3 d = m.hi - m.lo;
        hex(size, std::max(d.x, 0.05)), hex(size, std::max(d.y, 0.05)), hex(size, std::max(d.z, 0.05)), hex(size, 0);
        locator("Box", (m.hi + m.lo) * 0.5, size + " )\n");
    } else {
        for (const auto& f : m.faces) {
            if (n >= kMostSlabs) break;
            V3 p[3];
            const u32 c[3] = {f.a, f.c, f.b}; // (as its faces are clockwise)
            for (int i = 0; i < 3; ++i) p[i] = {m.points[c[i]].p[0], m.points[c[i]].p[1], m.points[c[i]].p[2]};
            const V3 up = cross(p[1] - p[0], p[2] - p[0]);
            if (length(up) < 0.02 || unit(up).y < 0.5) continue;
            slabs += "Piece {\n    Index: " + str(n) + "\n    Material: 0\n    VertexCount: 6\n    TriangleCount: 8\n    StreamCount: 1\n    Stream {\n        Format: FLOAT3\n        Tag: \"_POSITION\"\n";
            for (int i = 0; i < 6; ++i) {
                slabs += "        " + str(i) + " (";
                hex(slabs, p[i % 3].x), hex(slabs, p[i % 3].y - (i < 3 ? 0 : 0.3)), hex(slabs, p[i % 3].z);
                slabs += " )\n";
            }
            slabs += "    }\n    Triangles {\n        0 ( 0 2 1 )\n        1 ( 3 4 5 )\n        2 ( 0 1 4 )\n        3 ( 0 4 3 )\n        4 ( 1 2 5 )\n        5 ( 1 5 4 )\n        6 ( 2 0 3 )\n        7 ( 2 3 5 )\n    }\n}\n";
            locator("Convex", {}, "    ConvexPiece: " + str(n) + "\n");
        }
        if (!n) return true;
    }
    const std::size_t k = slabs.empty() ? 0 : n;
    o += "Global {\n    VertexCount: " + str(k * 6) + "\n    TriangleCount: " + str(k * 8) + "\n    MaterialCount: " + str(k ? 1 : 0) + "\n    PieceCount: " + str(k) + "\n    PartCount: 1\n    LocatorCount: " + str(n) + "\n}\n";
    if (k) o += "Material {\n    Alias: \"convex\"\n    Effect: \"dry.void\"\n}\n" + slabs;
    o += "Part {\n    Name: \"defaultpart\"\n    PieceCount: 0\n    LocatorCount: " + str(n) + "\n    Pieces:\n    Locators:";
    for (std::size_t i = 0; i < n; ++i) o += " " + str(i);
    return save(stem, ".pic", o + "\n}\n" + locators);
}

// Where a crossing's asphalt goes, flat as its ways are: between all its ends where it is small, else along each of them
Mesh asphalt_mesh(const Crossing& x) {
    Mesh m;
    m.mats.push_back({"feditor_asfalto.bmp", false, {1, 1, 1}});
    const auto point = [&](const V3& v) {
        Mesh::Point p;
        p.p[0] = static_cast<float>(v.x), p.p[1] = static_cast<float>(v.y), p.p[2] = static_cast<float>(v.z);
        p.n[1] = 1;
        p.uv[0] = static_cast<float>(v.x / 6), p.uv[1] = static_cast<float>(v.z / 6);
        m.points.push_back(p);
        return static_cast<u32>(m.points.size() - 1);
    };
    const auto up = [&](u32 a, u32 b, u32 c) { // whichever way it comes: seen from above
        const auto& p = m.points;
        const double k = (static_cast<double>(p[b].p[2]) - p[a].p[2]) * (static_cast<double>(p[c].p[0]) - p[a].p[0]) - (static_cast<double>(p[b].p[0]) - p[a].p[0]) * (static_cast<double>(p[c].p[2]) - p[a].p[2]);
        if (std::abs(k) < 1e-6) return;
        m.faces.push_back(k > 0 ? Mesh::Face{a, c, b, 0} : Mesh::Face{a, b, c, 0});
    };
    std::vector<V3> edge;
    double far = 0, low = 1e9, high = -1e9;
    for (const auto& c : x.curves) {
        Node a, b;
        a.pos = c.a, a.rot = c.ra, b.pos = c.b, b.rot = c.rb;
        const Way w(a, b, c.length);
        const int n = std::max(1, static_cast<int>(std::ceil(c.length / 2)));
        u32 last[2]{};
        for (int k = 0; k <= n; ++k) {
            const double t = static_cast<double>(k) / n;
            const V3 p = w.at(t), d = unit({w.dir(t).x, 0, w.dir(t).z}), r{-d.z, 0, d.x};
            const V3 s[2] = {p - r * 2.5, p + r * 2.5};
            const u32 i = point(s[0]), j = point(s[1]);
            if (k) up(last[0], last[1], i), up(i, last[1], j);
            last[0] = i, last[1] = j;
            edge.push_back(s[0]), edge.push_back(s[1]);
            low = std::min(low, p.y), high = std::max(high, p.y);
            for (const auto& e : x.arms) far = std::max(far, std::hypot(e.pos.x - p.x, e.pos.z - p.z));
        }
    }
    if (edge.empty() || far > 90 || high - low > 0.5 || x.arms.size() < 2) return m;
    // around all of them
    std::sort(edge.begin(), edge.end(), [](const V3& a, const V3& b) { return a.x < b.x || (a.x == b.x && a.z < b.z); });
    std::vector<V3> hull;
    for (int pass = 0; pass < 2; ++pass) {
        const std::size_t from = hull.size();
        for (const V3& p : edge) {
            while (hull.size() >= from + 2) {
                const V3 a = hull[hull.size() - 2], b = hull.back();
                if ((b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x) > 1e-9) break;
                hull.pop_back();
            }
            hull.push_back(p);
        }
        hull.pop_back();
        std::reverse(edge.begin(), edge.end());
    }
    if (hull.size() < 3) return m;
    m.points.clear();
    m.faces.clear();
    V3 mid;
    for (const V3& p : hull) mid = mid + p * (1.0 / static_cast<double>(hull.size()));
    const u32 c = point(mid);
    for (const V3& p : hull) (void)point(p);
    for (u32 i = 0; i < hull.size(); ++i) up(c, c + 1 + i, c + 1 + (i + 1) % static_cast<u32>(hull.size()));
    return m;
}

Mesh box_mesh(const V3& lo, const V3& hi) {
    Mesh m;
    m.mats.push_back({"feditor_gris.bmp", false, {1, 1, 1}});
    const auto face = [&](const V3& o, const V3& u, const V3& v) { // seen from outside: u to the right, v up
        const V3 n = unit(cross(u, v));
        const u32 b = static_cast<u32>(m.points.size());
        const V3 c[4] = {o, o + v, o + u + v, o + u};
        const double t[4][2] = {{0, 0}, {0, length(v)}, {length(u), length(v)}, {length(u), 0}};
        for (int i = 0; i < 4; ++i) {
            Mesh::Point p;
            p.p[0] = static_cast<float>(c[i].x), p.p[1] = static_cast<float>(c[i].y), p.p[2] = static_cast<float>(c[i].z);
            p.n[0] = static_cast<float>(n.x), p.n[1] = static_cast<float>(n.y), p.n[2] = static_cast<float>(n.z);
            p.uv[0] = static_cast<float>(t[i][0] / 4), p.uv[1] = static_cast<float>(-t[i][1] / 4);
            m.points.push_back(p);
        }
        m.faces.push_back({b, b + 1, b + 2, 0});
        m.faces.push_back({b, b + 2, b + 3, 0});
    };
    const V3 d{std::max(hi.x - lo.x, 0.05), std::max(hi.y - lo.y, 0.05), std::max(hi.z - lo.z, 0.05)};
    const V3 x{d.x, 0, 0}, y{0, d.y, 0}, z{0, 0, d.z}, no{};
    face(lo + z, x, y);                // to the south
    face(lo + x, no - x, y);           // to the north
    face(lo + x + z, no - z, y);       // to the east
    face(lo, z, y);                    // to the west
    face(lo + y + z, x, no - z);       // the top
    return m;
}


bool write_crossing(const std::filesystem::path& stem, const Crossing& x) {
    const std::string name = path_utf8(stem.filename());
    const auto str = [](auto v) { return std::to_string(v); };
    const auto f3 = [](const V3& v) {
        std::string o = "(";
        hex(o, v.x), hex(o, v.y), hex(o, v.z);
        return o + " )";
    };
    const auto f4 = [](double a, double b, double c, double d) {
        std::string o = "(";
        hex(o, a), hex(o, b), hex(o, c), hex(o, d);
        return o + " )";
    };
    const auto list = [&](const std::vector<int>& v, std::size_t n) {
        std::string o = "(";
        for (std::size_t i = 0; i < n; ++i) o += " " + str(i < v.size() ? v[i] : -1);
        return o + " )";
    };
    const auto one = [](double v) {
        std::string o;
        hex(o, v);
        return o.substr(2);
    };
    const auto way = [](const Crossing::Curve& c) {
        Node a, b;
        a.pos = c.a, a.rot = c.ra, b.pos = c.b, b.rot = c.rb;
        return Way(a, b, c.length);
    };
    // where its ways part, join and cross: who drives there looks at who else does
    struct Meet {
        int curve;
        double at;
    };
    struct Spot {
        int kind; // 0 parting, 1 joining, 2 crossing
        bool sharp;
        double radius;
        std::vector<Meet> who;
    };
    std::vector<Spot> spots;
    const auto apart = [&](const Crossing::Curve& p, const Crossing::Curve& q, double sp, double sq, double dp, double dq) { // how far along until 4 m are between them
        const Way a = way(p), b = way(q);
        double r = 0;
        for (; r < 60; r += 0.5) {
            const double u = sp + dp * r, v = sq + dq * r;
            if (u < 0 || v < 0 || u > p.length || v > q.length) break;
            if (length(a.at(u / p.length) - b.at(v / q.length)) > 4) break;
        }
        return r;
    };
    const int n = static_cast<int>(x.curves.size());
    for (const int kind : {0, 1}) {
        std::vector<bool> done(x.curves.size());
        for (int i = 0; i < n; ++i) {
            if (done[static_cast<std::size_t>(i)]) continue;
            const auto& c = x.curves[static_cast<std::size_t>(i)];
            Spot s{kind, false, 0, {{i, kind ? c.length : 0}}};
            for (int j = i + 1; j < n; ++j) {
                const auto& d = x.curves[static_cast<std::size_t>(j)];
                if (length(kind ? c.b - d.b : c.a - d.a) > 0.001) continue;
                done[static_cast<std::size_t>(j)] = true;
                s.who.push_back({j, kind ? d.length : 0});
                s.radius = std::max(s.radius, kind ? apart(c, d, c.length, d.length, -1, -1) : apart(c, d, 0, 0, 1, 1));
            }
            if (s.who.size() > 1) spots.push_back(s);
        }
    }
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            const auto &c = x.curves[static_cast<std::size_t>(i)], &d = x.curves[static_cast<std::size_t>(j)];
            if (length(c.a - d.a) < 0.001 || length(c.b - d.b) < 0.001) continue;
            const Way a = way(c), b = way(d);
            bool found = false;
            for (int p = 0; p < 20 && !found; ++p)
                for (int q = 0; q < 20 && !found; ++q) {
                    const V3 a0 = a.at(p / 20.0), a1 = a.at((p + 1) / 20.0), b0 = b.at(q / 20.0), b1 = b.at((q + 1) / 20.0);
                    const double k = (b1.z - b0.z) * (a1.x - a0.x) - (b1.x - b0.x) * (a1.z - a0.z);
                    if (std::abs(k) < 1e-9 || std::abs(a0.y - b0.y) > 4) continue;
                    const double u = ((b1.x - b0.x) * (a0.z - b0.z) - (b1.z - b0.z) * (a0.x - b0.x)) / k, v = ((a1.x - a0.x) * (a0.z - b0.z) - (a1.z - a0.z) * (a0.x - b0.x)) / k;
                    if (u < 0 || u > 1 || v < 0 || v > 1) continue;
                    const double s = (p + u) / 20, t = (q + v) / 20;
                    if (s < 0.01 || s > 0.99 || t < 0.01 || t > 0.99) continue;
                    found = true;
                    double r = 0;
                    for (const double e : {1.0, -1.0})
                        for (const double g : {1.0, -1.0}) r = std::max(r, apart(c, d, s * c.length, t * d.length, e, g));
                    spots.push_back({2, dot(unit(a.dir(s)), unit(b.dir(t))) >= 0.5, r, {{i, s * c.length}, {j, t * d.length}}});
                }
        }
    std::size_t meets = 0;
    for (const auto& s : spots) meets += s.who.size();

    const std::size_t arms = x.arms.size(), points = arms == 2 ? 2 : arms + 1;
    std::string o = "Header {\n    FormatVersion: 2\n    Source: \"Feditor\"\n    Type: \"Prefab\"\n    Name: \"" + name + "\"\n}\nGlobal {\n    NodeCount: " + str(arms) +
                    "\n    TerrainPointCount: 0\n    TerrainPointVariantCount: 0\n    NavCurveCount: " + str(n) + "\n    SignCount: 0\n    SpawnPointCount: 0\n    SemaphoreCount: " + str(x.lights.size()) +
                    "\n    MapPointCount: " + str(points) + "\n    TriggerPointCount: 0\n    IntersectionCount: " + str(meets) + "\n}\n";
    for (std::size_t i = 0; i < arms; ++i) {
        std::vector<int> in, out;
        for (int k = 0; k < n; ++k) {
            if (x.curves[static_cast<std::size_t>(k)].from == static_cast<int>(i)) in.push_back(k);
            if (x.curves[static_cast<std::size_t>(k)].to == static_cast<int>(i)) out.push_back(k);
        }
        o += "Node {\n    Index: " + str(i) + "\n    Position: " + f3(x.arms[i].pos) + "\n    Direction: " + f3(x.arms[i].dir) + "\n    InputLanes: " + list(in, 8) + "\n    OutputLanes: " + list(out, 8) +
             "\n\n    TerrainPointCount: 0\n    StreamCount: 0\n}\n";
    }
    // which ends each way comes from and leads to
    std::vector<u32> leads(x.curves.size());
    const auto follow = [&](const auto& self, int k, u32 from, int deep) -> u32 {
        const auto& c = x.curves[static_cast<std::size_t>(k)];
        u32& l = leads[static_cast<std::size_t>(k)];
        l |= from;
        if (c.to >= 0) l |= 1u << c.to | 1u << 8;
        if (deep < 12)
            for (const int q : c.next) l |= self(self, q, from, deep + 1) & 0xffffu;
        return l;
    };
    for (int k = 0; k < n; ++k)
        if (const int f = x.curves[static_cast<std::size_t>(k)].from; f >= 0) (void)follow(follow, k, 1u << (16 + f) | 1u << 24, 0);
    for (int k = 0; k < n; ++k) {
        const auto& c = x.curves[static_cast<std::size_t>(k)];
        o += "Curve {\n    Index: " + str(k) + "\n    Name: \"nav_" + str(k) + "\"\n\n    Flags: " + str(96 | c.blinker) + "\n\n    LeadsToNodes: " + str(leads[static_cast<std::size_t>(k)]) + "\n";
        if (c.light >= 0) o += "\n    SemaphoreID: " + str(c.light) + "\n";
        o += "\n    NextCurves: " + list(c.next, 4) + "\n    PrevCurves: " + list(c.prev, 4) + "\n\n    Length: " + one(c.length) + "\n\n    Bezier {\n        Start {\n            Position: " + f3(c.a) +
             "\n            Rotation: " + f4(c.ra.w, c.ra.x, c.ra.y, c.ra.z) + "\n        }\n        End {\n            Position: " + f3(c.b) + "\n            Rotation: " + f4(c.rb.w, c.rb.x, c.rb.y, c.rb.z) + "\n        }\n    }\n}\n";
    }
    for (const auto& l : x.lights)
        o += "Semaphore {\n    Position: " + f3(l.pos) + "\n    Rotation: " + f4(l.rot.w, l.rot.x, l.rot.y, l.rot.z) + "\n    Type: " + str(l.type) + "\n    SemaphoreID: " + str(l.id) + "\n    Intervals: " +
             f4(l.times[0], l.times[1], l.times[2], l.times[3]) + "\n    Cycle: " + one(l.offset) + "\n    Profile: \"cr_1x1\"\n}\n";
    V3 mid; // what the map and the GPS draw: its ends, and one in the middle where there are three or more
    for (const auto& a : x.arms) mid = mid + a.pos * (1.0 / static_cast<double>(arms));
    mid.y = 0;
    for (std::size_t i = 0; i < points; ++i) {
        const bool end = i < arms;
        std::vector<int> near;
        if (arms == 2) near = {static_cast<int>(1 - i)};
        else if (end) near = {static_cast<int>(arms)};
        else
            for (std::size_t k = 0; k < arms; ++k) near.push_back(static_cast<int>(k));
        o += "MapPoint {\n    Index: " + str(i) + "\n    MapVisualFlags: 3584\n    MapNavFlags: " + str(end ? (1u << i) | 0x300u : ((1u << arms) - 1) | 0x200u) + "\n    Position: " +
             f3(end ? V3{x.arms[i].pos.x, 0, x.arms[i].pos.z} : mid) + "\n    Neighbours: " + list(near, 6) + "\n}\n";
    }
    for (const auto& s : spots)
        for (std::size_t i = 0; i < s.who.size(); ++i) {
            char b[200];
            const u32 flags = i ? 0 : static_cast<u32>(s.who.size()) << 4 | (s.kind == 0 ? 0x10000u : s.kind == 1 ? 0x20000u : s.sharp ? 0x40000u : 0u);
            std::snprintf(b, sizeof b, "Intersection {\n    InterCurveID: %d\n    InterPosition: %.6f\n    InterRadius: %.6f\n    Flags: %u\n}\n", s.who[i].curve, s.who[i].at, s.radius, flags);
            o += b;
        }
    return write_disk(std::filesystem::path(stem).concat(".pip"), o);
}

} // namespace omsi::ets2
