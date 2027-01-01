#include "omsi/sco_texture_tools.hpp"

#include "editor/sco_texture_detail.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/path_utf8.hpp"
#include "omsi/texture_season.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <thread>
#include <unordered_map>

// Several objects, one texture. Each texture gets a rectangle of the new one (only the part of it that is used), with a
// margin around it that goes on as the texture itself would, so that its smaller versions do not take the colour of the
// neighbour. OMSI repeats a texture past its edge and a rectangle cannot: a face that goes past it is cut there, and every
// piece goes back to the start. The faces stay where they were and look the same.

namespace omsi::sco_texture {

namespace fs = std::filesystem;
using namespace detail;

namespace {

struct Cell {
    fs::path file, nightmap;
    int tw = 0, th = 0;                      // the texture's size
    double u0 = 1e9, v0 = 1e9, u1 = -1e9, v1 = -1e9; // the part that is used
    bool repeats = false;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; // the same in its pixels
    int margin = 8;
    int x = 0, y = 0, w = 0, h = 0; // where it is in the new one (without the margin)
};

struct Tri {
    o3d::Vertex v[3];
    int cell = -1;
};

// A vertex while it is cut (with twice the digits: two faces that share an edge are cut at the same point).
struct Corner {
    double p[3], n[3], uv[2];
};
Corner corner(const o3d::Vertex& v) {
    Corner c;
    for (int k = 0; k < 3; ++k) c.p[k] = v.position[k], c.n[k] = v.normal[k];
    c.uv[0] = v.uv[0], c.uv[1] = v.uv[1];
    return c;
}
Corner between(const Corner& a, const Corner& b, int axis, double at) {
    // (always from the same end, whichever face asks)
    const bool turn = std::lexicographical_compare(b.p, b.p + 3, a.p, a.p + 3);
    const Corner &A = turn ? b : a, &B = turn ? a : b;
    const double t = (at - A.uv[axis]) / (B.uv[axis] - A.uv[axis]);
    Corner c;
    for (int k = 0; k < 3; ++k) c.p[k] = A.p[k] + (B.p[k] - A.p[k]) * t, c.n[k] = A.n[k] + (B.n[k] - A.n[k]) * t;
    for (int k = 0; k < 2; ++k) c.uv[k] = A.uv[k] + (B.uv[k] - A.uv[k]) * t;
    c.uv[axis] = at;
    return c;
}
void clip(std::vector<Corner>& poly, int axis, double at, bool above) {
    std::vector<Corner> out;
    out.reserve(poly.size() + 1);
    const auto in = [&](const Corner& c) { return above ? c.uv[axis] >= at : c.uv[axis] <= at; };
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const Corner &a = poly[i], &b = poly[(i + 1) % poly.size()];
        if (in(a)) out.push_back(a);
        if (in(a) != in(b) && a.uv[axis] != at && b.uv[axis] != at) out.push_back(between(a, b, axis, at));
    }
    poly.swap(out);
}

// The face in pieces, each within one repeat of the texture and brought back to 0..1. false: more than `most`.
bool pieces(const o3d::Vertex tri[3], double eu, double ev, bool may_cut, std::size_t most, std::vector<Tri>& out, bool& cut) {
    const Corner c[3] = {corner(tri[0]), corner(tri[1]), corner(tri[2])};
    double lo[2], hi[2];
    int first[2], last[2]; // the repeats it touches
    const double e[2] = {eu, ev};
    for (int k = 0; k < 2; ++k) {
        lo[k] = (std::min)({c[0].uv[k], c[1].uv[k], c[2].uv[k]}), hi[k] = (std::max)({c[0].uv[k], c[1].uv[k], c[2].uv[k]});
        first[k] = static_cast<int>(std::floor(lo[k] + e[k]));
        last[k] = (std::max)(first[k], static_cast<int>(std::ceil(hi[k] - e[k])) - 1);
    }
    const long long tiles = static_cast<long long>(last[0] - first[0] + 1) * (last[1] - first[1] + 1);
    if (tiles == 1) {
        Tri t;
        for (int i = 0; i < 3; ++i) {
            t.v[i] = tri[i];
            for (int k = 0; k < 2; ++k) t.v[i].uv[k] = static_cast<float>(c[i].uv[k] - first[k]);
        }
        out.push_back(t);
        return true;
    }
    if (!may_cut || tiles > static_cast<long long>(most) * 4) return false;
    cut = true;
    const std::size_t had = out.size();
    std::vector<Corner> strip, p;
    for (int j = first[1]; j <= last[1]; ++j) {
        strip.assign(c, c + 3);
        if (j > first[1]) clip(strip, 1, j, true);
        if (j < last[1]) clip(strip, 1, j + 1, false);
        for (int i = first[0]; i <= last[0] && strip.size() >= 3; ++i) {
            p = strip;
            if (i > first[0]) clip(p, 0, i, true);
            if (i < last[0]) clip(p, 0, i + 1, false);
            for (std::size_t q = 1; q + 1 < p.size(); ++q) {
                const Corner* w[3] = {&p[0], &p[q], &p[q + 1]};
                double a[3], b[3];
                for (int k = 0; k < 3; ++k) a[k] = w[1]->p[k] - w[0]->p[k], b[k] = w[2]->p[k] - w[0]->p[k];
                const double x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
                if (x * x + y * y + z * z < 1e-16) continue; // (nothing left of it)
                Tri t;
                for (int v = 0; v < 3; ++v) {
                    double len = std::sqrt(w[v]->n[0] * w[v]->n[0] + w[v]->n[1] * w[v]->n[1] + w[v]->n[2] * w[v]->n[2]);
                    if (len < 1e-9) len = 1.0;
                    for (int k = 0; k < 3; ++k) t.v[v].position[k] = static_cast<float>(w[v]->p[k]), t.v[v].normal[k] = static_cast<float>(w[v]->n[k] / len);
                    t.v[v].uv[0] = static_cast<float>(w[v]->uv[0] - i), t.v[v].uv[1] = static_cast<float>(w[v]->uv[1] - j);
                }
                out.push_back(t);
                if (out.size() - had > most) return false;
            }
        }
    }
    return true;
}

// ---- the rectangles' places ----

bool pack(std::vector<Cell*>& cells, int W, int H, double s) {
    const auto side = [&](int n) { return (std::max)(4, (static_cast<int>(std::ceil(static_cast<double>(n) * s - 1e-6)) + 3) & ~3); };
    std::sort(cells.begin(), cells.end(), [](const Cell* a, const Cell* b) {
        const int ha = a->y1 - a->y0, hb = b->y1 - b->y0;
        return ha != hb ? ha > hb : a->x1 - a->x0 > b->x1 - b->x0;
    });
    struct Step {
        int x, y, w;
    };
    std::vector<Step> line{{0, 0, W}}; // the outline of what is taken, from the left
    for (Cell* c : cells) {
        const int w = side(c->x1 - c->x0) + 2 * c->margin, h = side(c->y1 - c->y0) + 2 * c->margin;
        int best_y = H + 1, best = -1, best_w = 0;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (line[i].x + w > W) break;
            int y = 0;
            for (std::size_t j = i; j < line.size() && line[j].x < line[i].x + w; ++j) y = (std::max)(y, line[j].y);
            if (y + h <= H && (y < best_y || (y == best_y && line[i].w < best_w))) best_y = y, best = static_cast<int>(i), best_w = line[i].w;
        }
        if (best < 0) return false;
        const int x = line[static_cast<std::size_t>(best)].x;
        c->x = x + c->margin, c->y = best_y + c->margin, c->w = w - 2 * c->margin, c->h = h - 2 * c->margin;
        std::vector<Step> now(line.begin(), line.begin() + best);
        now.push_back({x, best_y + h, w});
        for (std::size_t i = static_cast<std::size_t>(best); i < line.size(); ++i) {
            const int end = line[i].x + line[i].w;
            if (end <= x + w) continue;
            const int from = (std::max)(line[i].x, x + w);
            now.push_back({from, line[i].y, end - from});
        }
        line.clear();
        for (const Step& q : now) {
            if (!line.empty() && line.back().y == q.y) line.back().w += q.w;
            else line.push_back(q);
        }
    }
    return true;
}

// The smallest texture they fit in, all but at their size; else the largest one, with them smaller. 0: not even so.
double place(std::vector<Cell*>& cells, int largest, int& W, int& H) {
    std::vector<std::pair<int, int>> sizes;
    for (int w = 64; w <= largest; w *= 2)
        for (int h = (std::max)(64, w / 2); h <= largest && h <= w * 2; h *= 2) sizes.push_back({w, h});
    std::sort(sizes.begin(), sizes.end(), [](const auto& a, const auto& b) {
        const long long x = static_cast<long long>(a.first) * a.second, y = static_cast<long long>(b.first) * b.second;
        return x != y ? x < y : (a.first == a.second) > (b.first == b.second);
    });
    const auto fits = [&](int w, int h, double lo, double hi, int tries) { // the largest scale that fits, between the two; 0: none
        if (pack(cells, w, h, hi)) return hi;
        if (!pack(cells, w, h, lo)) return 0.0;
        for (int i = 0; i < tries; ++i) {
            const double m = 0.5 * (lo + hi);
            (pack(cells, w, h, m) ? lo : hi) = m;
        }
        (void)pack(cells, w, h, lo);
        return lo;
    };
    double room = 0.0;
    for (const Cell* c : cells) room += 0.94 * 0.94 * static_cast<double>(c->x1 - c->x0) * static_cast<double>(c->y1 - c->y0);
    for (const auto& [w, h] : sizes) {
        W = w, H = h;
        if (static_cast<double>(w) * h < room) continue;
        if (const double s = fits(w, h, 0.94, 1.0, 5); s > 0.0) return s;
    }
    return fits(W, H, 0.05, 1.0, 10);
}

template <class Fn>
void in_rows(int n, Fn fn) {
    const int hands = n > 128 ? (std::clamp)(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 8) : 1;
    std::vector<std::thread> crew;
    for (int k = 1; k < hands; ++k) crew.emplace_back(fn, n * k / hands, n * (k + 1) / hands);
    fn(0, n / hands);
    for (auto& t : crew) t.join();
}

// The picture in its rectangle, margin and all. s may have another size than the texture it goes with (a night picture).
void lay(Picture& to, const Cell& c, const Picture& s) {
    const double kx = static_cast<double>(c.x1 - c.x0) / c.w, ky = static_cast<double>(c.y1 - c.y0) / c.h; // the texture's pixels in one of here
    const double fx = kx * s.w / c.tw, fy = ky * s.h / c.th;                                                // and the picture's
    const bool same = std::fabs(fx - 1.0) < 1e-9 && std::fabs(fy - 1.0) < 1e-9;
    const int nx = (std::clamp)(static_cast<int>(std::ceil(fx - 0.01)), 1, 32), ny = (std::clamp)(static_cast<int>(std::ceil(fy - 0.01)), 1, 32);
    const auto wrap = [](int v, int n) { return (v %= n) < 0 ? v + n : v; };
    in_rows(c.h + 2 * c.margin, [&](int from, int to_row) {
        for (int j = from - c.margin; j < to_row - c.margin; ++j)
            for (int i = -c.margin; i < c.w + c.margin; ++i) {
                std::uint8_t* d = &to.rgba[(static_cast<std::size_t>(c.y + j) * static_cast<std::size_t>(to.w) + static_cast<std::size_t>(c.x + i)) * 4];
                if (same) {
                    std::memcpy(d, &s.rgba[(static_cast<std::size_t>(wrap(c.y0 + j, s.h)) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>(wrap(c.x0 + i, s.w))) * 4], 4);
                    continue;
                }
                double sum[4]{};
                for (int b = 0; b < ny; ++b)
                    for (int a = 0; a < nx; ++a) {
                        const double x = (c.x0 + (i + (a + 0.5) / nx) * kx) * s.w / c.tw - 0.5, y = (c.y0 + (j + (b + 0.5) / ny) * ky) * s.h / c.th - 0.5;
                        const int X = static_cast<int>(std::floor(x)), Y = static_cast<int>(std::floor(y));
                        const double gx = x - X, gy = y - Y;
                        for (int q = 0; q < 4; ++q) {
                            const double g = (q & 1 ? gx : 1.0 - gx) * (q & 2 ? gy : 1.0 - gy);
                            const std::uint8_t* p = &s.rgba[(static_cast<std::size_t>(wrap(Y + (q >> 1), s.h)) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>(wrap(X + (q & 1), s.w))) * 4];
                            for (int k = 0; k < 4; ++k) sum[k] += g * p[k];
                        }
                    }
                for (int k = 0; k < 4; ++k) d[k] = static_cast<std::uint8_t>((std::clamp)(sum[k] / (nx * ny) + 0.5, 0.0, 255.0));
            }
    });
}

struct SameVertex {
    std::size_t operator()(const std::array<std::uint32_t, 8>& v) const {
        std::uint64_t h = 1469598103934665603ull;
        for (const auto x : v) h = (h ^ x) * 1099511628211ull;
        return static_cast<std::size_t>(h ^ (h >> 31));
    }
};

// A material of a mesh of the copy
struct Group {
    std::string key;
    int slot = -1; // it stays as it was (else: in the new texture)
    int alpha = 0;
    o3d::MaterialFixed fixed{};
    std::vector<std::string> mods; // its lines after [matl]
    std::vector<Tri> tris;
};

} // namespace

BakeOut bake(const BakeIn& in, Pictures& files, Progress* p) {
    BakeOut out;
    const auto step = [&](float v) {
        if (p) p->done = v;
        return p && p->stop;
    };
    const char* const kStopped = "Cancelado.";
    const std::string name = plain_name(in.name).empty() ? "horneado" : plain_name(in.name);
    const std::string sheet = lower(name) + ".dds", sheet_night = lower(name) + "_n.dds";

    std::vector<Object> objects;
    std::set<fs::path> seen, keep;
    for (const auto& t : in.keep_out) keep.insert(key_of(t));
    for (const auto& f : in.objects) {
        if (!seen.insert(key_of(f)).second) continue;
        Object o = read_object(f, in.omsi_root);
        if (o.why.empty() && o.all_textures) o.why = "Elige sus texturas por nombre mientras funciona.";
        if (!o.why.empty()) out.refused.emplace_back(path_utf8(f.filename()), o.why);
        else objects.push_back(std::move(o));
        if (step(0.1f * static_cast<float>(seen.size()) / static_cast<float>(in.objects.size()))) return out.error = kStopped, out;
    }

    // which materials go in, their faces cut, and how much of each texture is used
    std::vector<Cell> cells;
    std::map<std::pair<fs::path, fs::path>, int> cell_of;
    std::map<fs::path, std::pair<int, int>> size_of;
    std::vector<std::vector<std::vector<std::vector<Tri>>>> faces(objects.size()); // object, mesh, slot
    std::vector<std::vector<std::vector<int>>> which(objects.size());
    for (std::size_t oi = 0; oi < objects.size(); ++oi) {
        Object& o = objects[oi];
        faces[oi].resize(o.meshes.size()), which[oi].resize(o.meshes.size());
        for (std::size_t mi = 0; mi < o.meshes.size(); ++mi) {
            Mesh& m = o.meshes[mi];
            faces[oi][mi].resize(m.slots.size()), which[oi][mi].assign(m.slots.size(), -1);
            std::vector<std::size_t> many(m.slots.size(), 0);
            for (const auto& t : m.t) ++many[t.material];
            for (std::size_t si = 0; si < m.slots.size(); ++si) {
                Slot& s = m.slots[si];
                if (!many[si]) continue;
                ++out.materials_before, out.triangles_before += many[si];
                if (s.why == Why::none && keep.count(key_of(s.texture))) s.why = Why::chosen;
                if (s.why == Why::none) {
                    const auto [it, fresh] = size_of.try_emplace(key_of(s.texture), 0, 0);
                    if (fresh)
                        if (const auto pic = files.get(s.texture)) it->second = {pic->w, pic->h};
                    const auto [tw, th] = it->second;
                    if (tw <= 0) s.why = Why::missing;
                    std::vector<Tri> cutted;
                    bool cut = false;
                    const std::size_t most = (std::max)(static_cast<std::size_t>(1500), 3 * many[si]);
                    for (const auto& t : m.t) {
                        if (s.why != Why::none) break;
                        if (t.material != si) continue;
                        const o3d::Vertex v[3] = {m.v[t.i0], m.v[t.i1], m.v[t.i2]};
                        for (const auto& q : v)
                            if (!std::isfinite(q.uv[0]) || !std::isfinite(q.uv[1]) || std::fabs(q.uv[0]) > 1e5f || std::fabs(q.uv[1]) > 1e5f) s.why = Why::bad_uv;
                        if (s.why != Why::none) break;
                        // (two pixels past the edge are the modeller's hand: the margin has them)
                        const double eu = (std::min)(0.02, 2.0 / tw), ev = (std::min)(0.02, 2.0 / th);
                        if (cutted.size() >= most || !pieces(v, eu, ev, in.cut, most - cutted.size(), cutted, cut)) s.why = Why::repeats;
                    }
                    if (s.why == Why::none) {
                        fs::path lights; // its own [matl_nightmap] (the one in the night folder goes with the texture)
                        if (s.block >= 0)
                            if (const auto* b = o.blocks[static_cast<std::size_t>(s.block)].mod("[matl_nightmap]"); b && !b->values.empty()) {
                                for (const fs::path& from : {m.file, o.sco})
                                    if (lights.empty())
                                        if (const auto r = gfx::dx12::resolve_texture_path_day(from, b->values[0], in.omsi_root)) lights = *r;
                                if (lights.empty() || !files.get(lights)) s.why = Why::missing;
                            }
                        if (s.why == Why::none) {
                            const auto [c, first] = cell_of.try_emplace({key_of(s.texture), key_of(lights)}, static_cast<int>(cells.size()));
                            if (first) {
                                Cell n;
                                n.file = s.texture, n.nightmap = lights, n.tw = tw, n.th = th;
                                cells.push_back(n);
                            }
                            Cell& q = cells[static_cast<std::size_t>(c->second)];
                            q.repeats = q.repeats || cut;
                            for (auto& t : cutted) {
                                t.cell = c->second;
                                for (const auto& v : t.v)
                                    q.u0 = (std::min)(q.u0, static_cast<double>(v.uv[0])), q.u1 = (std::max)(q.u1, static_cast<double>(v.uv[0])),
                                    q.v0 = (std::min)(q.v0, static_cast<double>(v.uv[1])), q.v1 = (std::max)(q.v1, static_cast<double>(v.uv[1]));
                            }
                            which[oi][mi][si] = c->second;
                            faces[oi][mi][si] = std::move(cutted);
                        }
                    }
                }
            }
        }
        if (step(0.1f + 0.3f * static_cast<float>(oi + 1) / static_cast<float>(objects.size()))) return out.error = kStopped, out;
    }

    // objects none of whose textures can go in stay as they are; and those whose own textures would step on another's
    std::vector<char> on(objects.size(), 0);
    std::map<std::string, fs::path> fixed; // names a mesh we cannot write asks for
    for (std::size_t oi = 0; oi < objects.size(); ++oi) {
        const Object& o = objects[oi];
        std::set<Why> whys;
        std::vector<BakeOut::Left> left;
        for (std::size_t mi = 0; mi < o.meshes.size(); ++mi) {
            std::vector<char> has(o.meshes[mi].slots.size(), 0);
            for (const auto& t : o.meshes[mi].t) has[t.material] = 1;
            for (std::size_t si = 0; si < has.size(); ++si) {
                const Slot& s = o.meshes[mi].slots[si];
                on[oi] |= which[oi][mi][si] >= 0;
                if (!has[si] || s.why == Why::none || trimmed(s.name).empty()) continue; // (one that is only a colour has nothing to bring)
                whys.insert(s.why);
                const std::string tex = path_utf8(path_of(s.name));
                if (std::none_of(left.begin(), left.end(), [&](const auto& l) { return l.texture == tex && l.why == s.why; }))
                    left.push_back({path_utf8(o.sco.filename()), tex, s.why});
            }
        }
        if (!on[oi]) { // (one reason for all of them says more)
            out.refused.emplace_back(path_utf8(o.sco.filename()), whys.size() == 1 ? why_text(*whys.begin()) : "Ninguna de las texturas puede entrar en una sola.");
            continue;
        }
        auto now = fixed;
        for (const auto& m : o.meshes)
            for (const auto& s : m.slots)
                if (m.why != Why::none && !s.texture.empty()) {
                    const auto [it, fresh] = now.try_emplace(lower(bytes_of(s.texture.stem())), key_of(s.texture));
                    if (!fresh && it->second != key_of(s.texture)) on[oi] = 0;
                }
        if (on[oi]) fixed.swap(now), out.left.insert(out.left.end(), left.begin(), left.end());
        else out.refused.emplace_back(path_utf8(o.sco.filename()), why_text(Why::clash));
    }
    std::vector<char> used(cells.size(), 0);
    for (std::size_t oi = 0; oi < objects.size(); ++oi)
        if (on[oi])
            for (const auto& m : which[oi])
                for (const int c : m)
                    if (c >= 0) used[static_cast<std::size_t>(c)] = 1;
    std::vector<Cell*> list;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        Cell& c = cells[i];
        if (!used[i]) continue;
        // (whole blocks of 4 pixels of the original: one of its .dds goes in without losing anything again)
        c.x0 = static_cast<int>(std::floor(c.u0 * c.tw / 4.0 + 1e-3)) * 4, c.x1 = (std::max)(c.x0 + 4, static_cast<int>(std::ceil(c.u1 * c.tw / 4.0 - 1e-3)) * 4);
        c.y0 = static_cast<int>(std::floor(c.v0 * c.th / 4.0 + 1e-3)) * 4, c.y1 = (std::max)(c.y0 + 4, static_cast<int>(std::ceil(c.v1 * c.th / 4.0 - 1e-3)) * 4);
        c.margin = c.repeats || c.x1 - c.x0 >= c.tw || c.y1 - c.y0 >= c.th ? 16 : 8;
        list.push_back(&c);
    }
    if (list.empty()) return out.error = "Ninguna de las texturas puede entrar en una sola.", out;
    out.textures = static_cast<int>(list.size());
    out.scale = static_cast<float>(place(list, (std::clamp)(in.largest, 256, 8192), out.w, out.h));
    if (out.scale <= 0.f) return out.error = "Son demasiadas texturas para una sola: elegí menos objetos.", out;
    {
        double a = 0.0;
        std::set<fs::path> once;
        for (const Cell* c : list) {
            a += static_cast<double>(c->w) * c->h;
            if (once.insert(key_of(c->file)).second) out.inside.push_back(c->file);
        }
        out.full = static_cast<float>(a / (static_cast<double>(out.w) * out.h));
    }
    if (step(0.45f)) return out.error = kStopped, out;

    // each mesh's materials: those in the new texture that look alike become one
    std::vector<std::vector<std::vector<Group>>> groups(objects.size());
    for (std::size_t oi = 0; oi < objects.size(); ++oi) {
        const Object& o = objects[oi];
        groups[oi].resize(o.meshes.size());
        for (std::size_t mi = 0; mi < o.meshes.size() && on[oi]; ++mi) {
            const Mesh& m = o.meshes[mi];
            auto& gs = groups[oi][mi];
            std::vector<std::size_t> many(m.slots.size(), 0);
            for (const auto& t : m.t) ++many[t.material];
            for (std::size_t si = 0; si < m.slots.size(); ++si) {
                const int c = which[oi][mi][si];
                Group g;
                g.fixed = m.mats[si].fixed;
                const Block* b = m.slots[si].block >= 0 ? &o.blocks[static_cast<std::size_t>(m.slots[si].block)] : nullptr;
                if (c < 0) {
                    if (!many[si] && m.slots[si].why == Why::none) continue; // (no face has it)
                    g.slot = static_cast<int>(si);
                    out.materials_after += many[si] ? 1 : 0, out.triangles_after += many[si];
                    gs.push_back(std::move(g));
                    continue;
                }
                if (b)
                    for (const auto& md : b->mods) {
                        g.mods.push_back(md.tag == "[matl_nozwrite]" ? "[matl_noZwrite]" : md.tag == "[matl_nozcheck]" ? "[matl_noZcheck]" : md.tag);
                        if (md.tag == "[matl_alpha]") g.alpha = md.values.empty() ? 0 : std::atoi(md.values[0].c_str());
                        if (md.tag == "[matl_nightmap]") g.mods.push_back(sheet_night);
                        else g.mods.insert(g.mods.end(), md.values.begin(), md.values.end());
                    }
                g.key.assign(reinterpret_cast<const char*>(&g.fixed), sizeof(g.fixed));
                for (const auto& l : g.mods) g.key += "\n" + l;
                Group* to = nullptr;
                if (g.alpha == 2) { // glass is drawn in its turn: only with the one just before
                    if (!gs.empty() && gs.back().slot < 0 && gs.back().key == g.key) to = &gs.back();
                } else {
                    for (auto& q : gs)
                        if (q.slot < 0 && q.key == g.key) to = &q;
                }
                if (!to) {
                    gs.push_back(std::move(g));
                    to = &gs.back();
                    ++out.materials_after;
                }
                auto& f = faces[oi][mi][si];
                out.triangles_after += f.size();
                to->tris.insert(to->tris.end(), f.begin(), f.end());
                std::vector<Tri>().swap(f);
            }
        }
    }
    std::vector<const char*> seasons;
    for (const char* s : kSeasons)
        if (std::any_of(list.begin(), list.end(), [&](const Cell* c) { return !beside(c->file, s).empty(); })) seasons.push_back(s);
    const bool night = std::any_of(list.begin(), list.end(), [](const Cell* c) { return c->nightmap.empty() && !beside(c->file, "night").empty(); });
    const bool lights = std::any_of(list.begin(), list.end(), [](const Cell* c) { return !c->nightmap.empty(); });
    out.seasons = static_cast<int>(seasons.size()), out.night = night || lights;
    if (!in.write) return step(1.f), out;

    // ---- on the disk ----
    const char* const kNoRoom = "No se pudo escribir en la carpeta de OMSI.";
    Room room;
    if (!room.open(in.folder, name)) return out.error = kNoRoom, out;
    Carrier carrier(room.part, in.omsi_root);
    (void)carrier.free_name("texture", sheet), (void)carrier.free_name("texture", sheet_night); // (taken)
    const float layers = static_cast<float>(1 + seasons.size() + (night ? 1 : 0) + (lights ? 1 : 0));
    float laid = 0.f;
    const auto make = [&](const fs::path& to, const auto& picture_of, bool dark) {
        Picture im;
        im.w = out.w, im.h = out.h;
        im.rgba.assign(static_cast<std::size_t>(im.w) * static_cast<std::size_t>(im.h) * 4, 0);
        if (dark)
            for (std::size_t i = 3; i < im.rgba.size(); i += 4) im.rgba[i] = 255;
        for (const Cell* c : list) {
            const fs::path f = picture_of(*c);
            if (const auto pic = f.empty() ? nullptr : files.get(f)) lay(im, *c, *pic);
            if (p && p->stop) return false;
        }
        bool clear = false; // (only what shows: the empty room between them does not count)
        for (const Cell* c : list)
            for (int y = c->y; y < c->y + c->h && !clear && !dark; ++y)
                for (int x = c->x; x < c->x + c->w && !clear; ++x) clear = im.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 4 + 3] < 250;
        if (!write_dds(to, im, clear)) return false;
        carrier.count(to);
        out.alpha = out.alpha || clear;
        laid += 1.f;
        return !step(0.45f + 0.4f * laid / layers);
    };
    const fs::path tex = room.part / "texture";
    bool fine = make(tex / sheet, [](const Cell& c) { return c.file; }, false);
    for (const char* s : seasons)
        fine = fine && make(tex / s / sheet,
                            [&](const Cell& c) {
                                for (const auto& f : gfx::season_folder_chain(s))
                                    if (const auto q = beside(c.file, f.c_str()); !q.empty()) return q;
                                return c.file;
                            },
                            false);
    if (night) fine = fine && make(tex / "night" / sheet, [](const Cell& c) { return c.nightmap.empty() ? beside(c.file, "night") : fs::path{}; }, true);
    if (lights) fine = fine && make(tex / sheet_night, [](const Cell& c) { return c.nightmap; }, true);
    if (!fine) return out.error = p && p->stop ? kStopped : kNoRoom, out;

    // the textures of the meshes that stay as they are first: they need their own names
    for (std::size_t oi = 0; oi < objects.size(); ++oi)
        for (const auto& m : objects[oi].meshes)
            for (const auto& s : m.slots)
                if (on[oi] && m.why != Why::none && !s.texture.empty()) (void)carrier.texture(s.texture, s.name);

    std::map<std::uint64_t, std::string> twins; // meshes that came out the same
    for (std::size_t oi = 0; oi < objects.size(); ++oi) {
        if (!on[oi]) continue;
        const Object& o = objects[oi];
        std::vector<char> gone(o.lines.size(), 0);
        std::map<int, std::vector<Carrier::Line>> instead; // before that line
        std::map<int, std::string> now;                    // that line says
        for (std::size_t mi = 0; mi < o.meshes.size(); ++mi) {
            const Mesh& m = o.meshes[mi];
            auto& gs = groups[oi][mi];
            if (m.value_line < 0 || m.why != Why::none || m.t.empty()) continue; // (copied as it is, by its line)
            std::vector<o3d::Vertex> v;
            std::vector<o3d::TriangleU32> t;
            std::vector<o3d::Material> mats;
            std::unordered_map<std::array<std::uint32_t, 8>, std::uint32_t, SameVertex> known;
            const auto put = [&](const o3d::Vertex& q) {
                std::array<std::uint32_t, 8> k{};
                std::memcpy(k.data(), &q, sizeof(q));
                const auto [it, fresh] = known.try_emplace(k, static_cast<std::uint32_t>(v.size()));
                if (fresh) v.push_back(q);
                return it->second;
            };
            std::map<std::string, int> nth;
            std::vector<Carrier::Line> fresh_blocks;
            for (const Group& g : gs) {
                const auto id = static_cast<std::uint16_t>(mats.size());
                o3d::Material mat;
                mat.fixed = g.fixed;
                if (g.slot >= 0) {
                    const Slot& s = m.slots[static_cast<std::size_t>(g.slot)];
                    mat.texture = s.name;
                    if (!s.texture.empty()) {
                        const auto as = carrier.texture(s.texture, s.name);
                        if (!as) return out.error = "No se pudo escribir en la carpeta de OMSI.", out;
                        mat.texture = *as;
                    }
                    const int k = nth[lower(mat.texture)]++;
                    if (s.block >= 0) {
                        const Block& b = o.blocks[static_cast<std::size_t>(s.block)];
                        for (int i = b.from + 1; i < b.to; ++i)
                            if (!trimmed(o.lines[static_cast<std::size_t>(i)]).empty()) {
                                now[i] = mat.texture;
                                break;
                            }
                        if (b.nth_line >= 0) now[b.nth_line] = std::to_string(k);
                    }
                    for (const auto& q : m.t)
                        if (q.material == g.slot) t.push_back({put(m.v[q.i0]), put(m.v[q.i1]), put(m.v[q.i2]), id});
                } else {
                    mat.texture = sheet;
                    const int k = nth[sheet]++;
                    if (!g.mods.empty()) {
                        for (const std::string& l : {std::string("[matl]"), sheet, std::to_string(k), std::string()}) fresh_blocks.push_back({l, true});
                        for (const auto& l : g.mods) {
                            if (l.front() == '[' && !fresh_blocks.back().text.empty()) fresh_blocks.push_back({"", true});
                            fresh_blocks.push_back({l, l == sheet_night});
                        }
                        fresh_blocks.push_back({"", true});
                    }
                    for (const Tri& q : g.tris) {
                        const Cell& c = cells[static_cast<std::size_t>(q.cell)];
                        std::uint32_t ix[3];
                        for (int i = 0; i < 3; ++i) {
                            o3d::Vertex w = q.v[i];
                            w.uv[0] = static_cast<float>((c.x + (static_cast<double>(w.uv[0]) * c.tw - c.x0) * c.w / (c.x1 - c.x0)) / out.w);
                            w.uv[1] = static_cast<float>((c.y + (static_cast<double>(w.uv[1]) * c.th - c.y0) * c.h / (c.y1 - c.y0)) / out.h);
                            ix[i] = put(w);
                        }
                        t.push_back({ix[0], ix[1], ix[2], id});
                    }
                }
                mats.push_back(std::move(mat));
            }
            // the old [matl] of what went in give way to the new ones
            int at = m.value_line + 1;
            bool first = true;
            for (std::size_t si = 0; si < m.slots.size(); ++si) {
                if (which[oi][mi][si] < 0 || m.slots[si].block < 0) continue;
                const Block& b = o.blocks[static_cast<std::size_t>(m.slots[si].block)];
                for (int i = b.from; i < b.to; ++i) gone[static_cast<std::size_t>(i)] = 1;
                at = first ? b.from : (std::min)(at, b.from);
                first = false;
            }
            instead[at] = std::move(fresh_blocks);
            std::uint64_t h = 1469598103934665603ull;
            const auto mix = [&](const void* d, std::size_t n) {
                for (std::size_t i = 0; i < n; ++i) h = (h ^ static_cast<const std::uint8_t*>(d)[i]) * 1099511628211ull;
            };
            mix(v.data(), v.size() * sizeof(o3d::Vertex)), mix(t.data(), t.size() * sizeof(o3d::TriangleU32));
            for (const auto& q : mats) mix(&q.fixed, sizeof(q.fixed)), mix(q.texture.data(), q.texture.size());
            auto& file = twins[h];
            if (file.empty()) {
                std::string stem = plain_name(bytes_of(m.file.stem()));
                file = carrier.free_name("model", (stem.empty() ? "malla" : stem) + ".o3d");
                if (!write_o3d(room.part / "model" / file, v, t, mats, m.has_axes ? &m.axes : nullptr)) return out.error = kNoRoom, out;
                carrier.count(room.part / "model" / file);
            }
            now[m.value_line] = "model\\" + file;
        }
        std::vector<Carrier::Line> lines;
        const fs::path rel = o.sco.lexically_relative(in.omsi_root);
        lines.push_back({"Copia hecha con Feditor. Original: " + bytes_of(rel.empty() ? o.sco.filename() : rel), true});
        lines.push_back({"", true});
        for (std::size_t i = 0; i < o.lines.size(); ++i) {
            if (const auto it = instead.find(static_cast<int>(i)); it != instead.end())
                for (auto& l : it->second) lines.push_back(std::move(l));
            if (gone[i]) continue;
            const auto it = now.find(static_cast<int>(i));
            lines.push_back(it != now.end() ? Carrier::Line{it->second, true} : Carrier::Line{o.lines[i], false});
        }
        const fs::path base = o.sco.parent_path();
        // (<its name>_<the bake's>: no two .sco called the same, see save_edited; one already baked drops its old bake's)
        std::string own = bytes_of(o.sco.stem());
        if (const std::string old = "_" + bytes_of(o.sco.parent_path().filename()); own.size() > old.size() && own.ends_with(old)) own.resize(own.size() - old.size());
        const std::string file = carrier.free_name("", own + "_" + bytes_of(room.last.filename()) + ".sco");
        if (!write_lines(room.part / path_of(file), carrier.carry(lines, o.sco, base)) || carrier.failed) return out.error = kNoRoom, out;
        carrier.count(room.part / path_of(file));
        out.made.emplace_back(o.sco, room.last / path_of(file));
        if (step(0.85f + 0.14f * static_cast<float>(oi + 1) / static_cast<float>(objects.size()))) return out.made.clear(), out.error = kStopped, out;
    }
    if (!room.close()) return out.made.clear(), out.error = kNoRoom, out;
    out.texture = room.last / "texture" / sheet;
    step(1.f);
    return out;
}

} // namespace omsi::sco_texture
