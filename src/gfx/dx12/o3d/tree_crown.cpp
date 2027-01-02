// Trees with a real crown. OMSI draws a tree as its picture on two crossed boards: flat from everywhere. Here that same
// picture is turned round its stem: a round trunk and some ten thousand small leaves standing in the volume the
// outline sweeps, each showing the bit of the picture that lies at its place - so every kind keeps its colours and its
// shape. One mesh a picture, made on a worker and shared by all its trees; those near the camera draw it (draw.cpp),
// the far ones and the shadows stay with the boards.
// No tree is round: a crown has a few boughs that reach out, hollows between them and gaps in its leaves. Two such crowns a
// picture, and each tree turns, stretches and leans the one it has in its own way (tree_own_shape) - by its object's
// number, so that it is the same tree tomorrow, and nothing of it is in the map.

#include "omsi/path_utf8.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "gfx/dx12/hello_o3d_renderer.hpp"
#include "gfx/dx12/o3d/internal.hpp"
#include "omsi/job_system.hpp"
#include "omsi/logger.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <memory>
#include <mutex>
#include <vector>

namespace omsi::gfx::dx12 {
void proc_upload_into_chunk(HelloO3dRenderer::Impl& d, GpuMeshChunk& chunk, const omsi::o3d::Vertex* vertices,
                            std::uint32_t vertex_count, const std::uint32_t* indices, std::uint32_t index_count); // mesh.cpp
namespace {

constexpr int kW = 64, kH = 96;
// The big pieces deep inside fill the crown, the middling ones break its outline, the small ones are its leaves: in that
// order, so that a tree further off draws only the first of them.
constexpr int kBig = 900, kMid = 2100, kLeaves = 10500;

struct Rng {
    std::uint32_t s;
    float operator()() { // 0..1
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return static_cast<float>(s >> 8) / 16777216.f;
    }
};

struct V3 {
    float x, y, z;
};
V3 norm(V3 a) {
    const float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
    return l > 1e-6f ? V3{a.x / l, a.y / l, a.z / l} : V3{0.f, 0.f, 1.f};
}
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// A piece of the picture's trunk that is bark all over: rows v0..v1 (from the bottom), columns u0..u1, 0..1 each. The trunk
// is papered with nothing else: a fixed column of the picture left the bark where it bends or thins out, and the trunk
// ended there in a point with the crown in the air above it.
struct Bark {
    bool ok = false;
    float u0 = 0.f, u1 = 0.f, v0 = 0.f, v1 = 0.f, mid = 0.5f, r = 0.f;
};
Bark find_bark(const CpuRgbaImage& img, const float below) { // below: only under this height
    const int w = static_cast<int>(img.width), h = static_cast<int>(img.height), rows = (std::min)(h, static_cast<int>(below * static_cast<float>(h)));
    std::vector<int> lo(static_cast<std::size_t>((std::max)(rows, 0)), 0), hi(lo.size(), -1);
    std::vector<float> wide, mid;
    for (int y = 0; y < rows; ++y) { // the widest run of the row (a gap of a pixel is still bark)
        const unsigned char* p = reinterpret_cast<const unsigned char*>(img.rgba.data()) + static_cast<std::size_t>(h - 1 - y) * w * 4u;
        int a = -1, last = -9, best = 0;
        for (int x = 0; x <= w; ++x) {
            const bool on = x < w && p[x * 4 + 3] >= 128;
            if (on) {
                if (x - last > 2) a = x;
                last = x;
            }
            if (a >= 0 && last - a + 1 > best) best = last - a + 1, lo[static_cast<std::size_t>(y)] = a, hi[static_cast<std::size_t>(y)] = last;
        }
        if (best > 0 && best < w / 3) wide.push_back(static_cast<float>(best)), mid.push_back(static_cast<float>(lo[static_cast<std::size_t>(y)] + hi[static_cast<std::size_t>(y)] + 1) * 0.5f);
        else hi[static_cast<std::size_t>(y)] = -1;
    }
    Bark b;
    if (wide.size() < 2) return b;
    std::nth_element(wide.begin(), wide.begin() + static_cast<std::ptrdiff_t>(wide.size() / 2), wide.end());
    std::nth_element(mid.begin(), mid.begin() + static_cast<std::ptrdiff_t>(mid.size() / 2), mid.end());
    const float usual = wide[wide.size() / 2];
    b.r = usual * 0.5f / static_cast<float>(w);
    b.mid = mid[mid.size() / 2] / static_cast<float>(w);
    // the largest upright rectangle of bark, no narrower than half the trunk
    const int need = (std::max)(1, static_cast<int>(usual * 0.5f));
    float most = 0.f;
    for (int y0 = 0; y0 < rows; y0 += (std::max)(1, rows / 64)) {
        int a = 0, e = w;
        for (int y = y0; y < rows; ++y) {
            if (hi[static_cast<std::size_t>(y)] < 0) break;
            a = (std::max)(a, lo[static_cast<std::size_t>(y)]);
            e = (std::min)(e, hi[static_cast<std::size_t>(y)]);
            if (e - a + 1 < need) break;
            const float size = static_cast<float>(e - a + 1) * static_cast<float>(y - y0 + 1);
            if (size <= most) continue;
            most = size;
            const float in = e - a >= 4 ? 1.f : 0.5f; // (the edge pixels blend with the nothing beside them)
            b.u0 = (static_cast<float>(a) + in) / static_cast<float>(w), b.u1 = (static_cast<float>(e + 1) - in) / static_cast<float>(w);
            b.v0 = (static_cast<float>(y0) + 0.5f) / static_cast<float>(h), b.v1 = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
            b.ok = true;
        }
    }
    return b;
}

// In the boards' own unit space: 1 wide, 1 high, the root at the origin; uv (0, 0) = top left of the picture.
// shape: 0 round, 1 and 2 two crowns with boughs.
bool grow(const CpuRgbaImage& img, const int shape, std::vector<omsi::o3d::Vertex>& vs, std::vector<std::uint32_t>& is, std::uint32_t& few, std::uint32_t& half) {
    const int w = static_cast<int>(img.width), h = static_cast<int>(img.height);
    if (w < 8 || h < 8 || img.rgba.size() < static_cast<std::size_t>(w) * h * 4u) return false;
    std::vector<int> hit(kW * kH, 0), all(kW * kH, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const std::size_t c = static_cast<std::size_t>(y * kH / h) * kW + static_cast<std::size_t>(x * kW / w);
            ++all[c];
            if (img.rgba[(static_cast<std::size_t>(y) * w + x) * 4u + 3u] >= 128) ++hit[c];
        }
    const auto solid = [&](int cx, int cy) { // cy from the bottom
        if (cx < 0 || cx >= kW || cy < 0 || cy >= kH) return false;
        const std::size_t c = static_cast<std::size_t>(kH - 1 - cy) * kW + static_cast<std::size_t>(cx);
        return hit[c] * 5 >= all[c] * 2 && all[c] > 0;
    };
    float left[kH]{}, right[kH]{}, widest = 0.f; // how far the outline goes from the middle, by row
    int filled = 0, top = -1;
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x) {
            if (!solid(x, y)) continue;
            ++filled;
            top = y;
            const float a = (static_cast<float>(x) + 0.5f) / kW - 0.5f;
            if (a < 0.f) left[y] = (std::max)(left[y], -a);
            else right[y] = (std::max)(right[y], a);
            widest = (std::max)(widest, std::fabs(a));
        }
    if (filled < kW * kH / 25 || filled > kW * kH * 93 / 100 || widest < 0.12f || top < 8) return false;
    int base = 0; // the row the crown starts at
    while (base < top && left[base] + right[base] < widest * 0.7f) ++base;
    Bark bark;
    if (base > 0) {
        bark = find_bark(img, static_cast<float>(base) / kH);
        if (base >= 4 && !bark.ok) return false; // (a crown with nothing that holds it up: the boards show the picture as it is)
        if (base > kH * 85 / 100) return false;
    }
    if (base < 4) { // wide down to the ground, but mostly air there: stakes round a young tree, reeds, bare stems side by side
        float in = 0.f, room = 0.f;
        for (int y = 0; y < kH / 4; ++y) {
            for (int x = 0; x < kW; ++x) in += solid(x, y) ? 1.f : 0.f;
            room += (left[y] + right[y]) * kW;
        }
        if (in < room * 0.5f) return false;
    }

    const auto vert = [&](V3 p, V3 n, float u, float v) {
        omsi::o3d::Vertex o{};
        o.position[0] = p.x, o.position[1] = p.y, o.position[2] = p.z;
        o.normal[0] = n.x, o.normal[1] = n.y, o.normal[2] = n.z;
        o.uv[0] = (std::clamp)(u, 0.002f, 0.998f), o.uv[1] = (std::clamp)(v, 0.002f, 0.998f);
        vs.push_back(o);
    };
    // the trunk: as thick as the picture's, thinner on its way up, and always well into the crown
    int low = base; // the leaves begin where the branches do, under the crown's full width
    if (bark.ok) {
        const float r0 = (std::clamp)(bark.r, 0.008f, 0.09f), um = (std::clamp)(bark.mid, 0.3f, 0.7f);
        while (low > 1 && left[low - 1] + right[low - 1] > r0 * 4.f + 0.08f) --low;
        const float zb = static_cast<float>(base) / kH, zt = zb + (static_cast<float>(top) / kH - zb) * 0.6f;
        constexpr int kSides = 8;
        // (the piece of bark over and over, every other one upside down, so that it meets itself)
        const float piece = (std::max)(bark.v1 - bark.v0, 0.02f);
        const int pieces = (std::clamp)(static_cast<int>(std::ceil(zt / piece)), 1, 24), rings = (std::max)(pieces + 1, 6);
        const float half = (bark.u1 - bark.u0) * 0.5f, uc = (bark.u0 + bark.u1) * 0.5f;
        const auto first = static_cast<std::uint32_t>(vs.size());
        for (int k = 0; k < rings; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(rings - 1), z = zt * t;
            const float r = r0 * (1.15f - 0.75f * t);
            const float along = rings == pieces + 1 ? static_cast<float>(k & 1) : std::fabs(std::remainder(t * static_cast<float>(pieces), 2.f));
            const float pv = 1.f - (bark.v0 + (bark.v1 - bark.v0) * along);
            for (int q = 0; q <= kSides; ++q) {
                const float a = 6.2831853f * static_cast<float>(q) / kSides;
                vert({um - 0.5f + r * std::cos(a), r * std::sin(a), z}, {std::cos(a), std::sin(a), 0.f}, uc + half * std::cos(a), pv);
            }
        }
        for (std::uint32_t k = 0; k + 1 < static_cast<std::uint32_t>(rings); ++k)
            for (std::uint32_t q = 0; q < kSides; ++q) {
                const std::uint32_t a = first + k * (kSides + 1) + q, b = a + kSides + 1;
                is.insert(is.end(), {a, a + 1, b + 1, a, b + 1, b});
            }
    }
    // the leaves
    std::vector<float> row_sum;
    float sum = 0.f;
    for (int y = low; y <= top; ++y) {
        const float r = 0.5f * (left[y] + right[y]);
        sum += r * r + 0.15f * widest * r; // (narrow ends get their share too)
        row_sum.push_back(sum);
    }
    if (sum <= 0.f) return false;
    Rng rnd{0x9E3779B9u ^ static_cast<std::uint32_t>(filled * 7919 + top + shape * 104729)};
    // the boughs (a > 0) and the hollows (a < 0): where round the stem, how high up the crown 0..1, how wide
    struct Bough {
        float ang, h, a, wide, tall;
    };
    std::vector<Bough> boughs;
    for (int k = 0; shape > 0 && k < 20; ++k)
        boughs.push_back({static_cast<float>(k) * 2.4f + rnd(), 0.04f + 0.96f * rnd(), k % 2 == 0 ? 0.22f + 0.2f * rnd() : -0.38f - 0.3f * rnd(),
                          0.3f + 0.3f * rnd(), 0.1f + 0.1f * rnd()});
    const float p1 = rnd() * 6.28f, p2 = rnd() * 6.28f, p3 = rnd() * 6.28f;
    const auto bulge = [&](float ang, float h) { // how far out the crown goes there, of what the picture says
        float s = 1.f;
        for (const Bough& b : boughs) {
            const float da = std::remainder(ang - b.ang, 6.2831853f) / b.wide, dh = (h - b.h) / b.tall;
            s += b.a * std::exp(-da * da - dh * dh);
        }
        return (std::clamp)(s, 0.42f, 1.32f);
    };
    const auto gap = [&](V3 p) { // sky between the boughs: no leaves there
        if (shape == 0) return false;
        const float k = 15.f / (std::max)(widest, 0.1f) * 0.45f;
        const float s = std::sin(p.x * k + p1 + 1.3f * std::sin(p.z * 17.f + p2)) * std::sin(p.y * k + p2 + 1.1f * std::sin(p.x * k * 0.7f + p3)) + 0.7f * std::sin(p.z * 23.f + p3 + p.x * k * 0.6f);
        return s < -0.5f;
    };
    const float zc = (static_cast<float>(base) + static_cast<float>(top)) * 0.5f / kH, zr = (std::max)(0.05f, static_cast<float>(top - base) * 0.5f / kH);
    for (int n = 0, made = 0; n < kLeaves * 6 && made < kLeaves; ++n) {
        const float pick = rnd() * sum;
        const int row = low + static_cast<int>(std::lower_bound(row_sum.begin(), row_sum.end(), pick) - row_sum.begin());
        const float ang = rnd() * 6.2831853f, ca = std::cos(ang), sa = std::sin(ang);
        const bool to_right = ca >= 0.f;
        const float reach = to_right ? right[(std::min)(row, top)] : left[(std::min)(row, top)];
        // (round it goes from the one side's reach to the other's, no step where they meet)
        const float round = reach * std::fabs(ca) + 0.5f * (left[(std::min)(row, top)] + right[(std::min)(row, top)]) * (1.f - std::fabs(ca));
        if (round <= 0.f || reach <= 0.f) continue;
        const bool big = made < kBig, leaf = made >= kMid;
        const float part = big ? 0.82f * std::sqrt(rnd()) : leaf ? 0.55f + 0.48f * std::sqrt(rnd()) : std::pow(rnd(), 0.4f), z = (static_cast<float>(row) + rnd()) / kH;
        const float out_to = shape == 0 ? 1.f : bulge(ang, (z * kH - static_cast<float>(low)) / (std::max)(1.f, static_cast<float>(top - low)));
        const float rho = round * part * out_to;
        const float u = 0.5f + (to_right ? 1.f : -1.f) * reach * part, v = 1.f - z;
        if (!solid(static_cast<int>(u * kW), static_cast<int>(z * kH))) continue;
        // (a bough that reaches out hangs a little, a hollow lies higher)
        const V3 at{rho * ca, rho * sa, shape == 0 ? z : (std::max)(0.01f, z - (out_to - 1.f) * 0.12f * part * widest)};
        if ((!big || part > 0.55f) && gap(at)) continue;
        const V3 out = norm({at.x / (std::max)(widest, 0.05f), at.y / (std::max)(widest, 0.05f), (z - zc) / zr});
        const V3 face = norm({out.x * 0.6f + rnd() * 1.6f - 0.8f, out.y * 0.6f + rnd() * 1.6f - 0.8f, out.z * 0.6f + rnd() * 1.6f - 0.8f});
        const V3 side = norm(cross({0.f, 0.f, 1.f}, face)), up = cross(face, side);
        const V3 shade = norm({out.x + (rnd() - 0.5f) * 0.5f, out.y + (rnd() - 0.5f) * 0.5f, out.z + (rnd() - 0.5f) * 0.5f});
        const float size = widest * (big ? 0.09f + 0.06f * rnd() : leaf ? 0.026f + 0.022f * rnd() : 0.045f + 0.03f * rnd()), turn = rnd() * 6.2831853f;
        const auto first = static_cast<std::uint32_t>(vs.size());
        for (int k = 0; k < 4; ++k) { // a crooked four-cornered piece, no two alike
            const float a = turn + 1.5708f * static_cast<float>(k) + (rnd() - 0.5f) * (leaf ? 0.2f : 0.7f), r = size * (leaf ? ((k & 1) ? 0.42f : 1.f) : 0.65f + 0.35f * rnd()); // (a leaf: long and narrow)
            const float s = std::cos(a) * r, t = std::sin(a) * r;
            vert({at.x + side.x * s + up.x * t, at.y + side.y * s + up.y * t, (std::max)(0.f, at.z + side.z * s + up.z * t)}, shade, u + s * (leaf ? 0.5f : 1.f), v - t * (leaf ? 0.5f : 1.f));
        }
        is.insert(is.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
        ++made;
        if (made == kMid) few = static_cast<std::uint32_t>(is.size());
        if (made == kLeaves * 45 / 100) half = static_cast<std::uint32_t>(is.size());
    }
    if (few == 0) few = static_cast<std::uint32_t>(is.size());
    if (half == 0) half = static_cast<std::uint32_t>(is.size());
    return is.size() > 600;
}

// A tree's two boards as make_tree_billboard_mesh(1, 1) has them, both faces, each in 12 x 16 pieces: four corners cannot
// bend round a bus.
void boards_in_pieces(std::vector<omsi::o3d::Vertex>& vs, std::vector<std::uint32_t>& is) {
    constexpr int kAcross = 12, kUp = 16;
    for (int board = 0; board < 2; ++board)
        for (const float face : {1.f, -1.f}) {
            const auto first = static_cast<std::uint32_t>(vs.size());
            for (int y = 0; y <= kUp; ++y)
                for (int x = 0; x <= kAcross; ++x) {
                    const float u = static_cast<float>(x) / kAcross, h = static_cast<float>(y) / kUp;
                    omsi::o3d::Vertex o{};
                    o.position[board] = u - 0.5f, o.position[2] = h;
                    o.normal[board == 0 ? 1 : 0] = board == 0 ? -face : face;
                    o.uv[0] = u, o.uv[1] = 1.f - h;
                    vs.push_back(o);
                }
            for (std::uint32_t y = 0; y < kUp; ++y)
                for (std::uint32_t x = 0; x < kAcross; ++x) {
                    const std::uint32_t a = first + y * (kAcross + 1) + x, b = a + kAcross + 1;
                    is.insert(is.end(), {a, a + 1, b + 1, a, b + 1, b});
                }
        }
}

} // namespace

struct TreeCrownJobs {
    struct Ready {
        std::string name;
        std::vector<omsi::o3d::Vertex> vs;
        std::vector<std::uint32_t> is;
        std::uint32_t few = 0, half = 0;
        bool second = false, round = false;
    };
    std::mutex mu;
    std::vector<Ready> ready;
};

void grow_one(HelloO3dRenderer::Impl& d, const std::string& name, const std::filesystem::path& picture) {
    if (!d.tree_crown_jobs) d.tree_crown_jobs = std::make_shared<TreeCrownJobs>();
    omsi::JobSystem::global().submit(
        [name, picture, jobs = d.tree_crown_jobs, round = !d.tree_shapes_made]() {
            try {
                const auto img = load_image_cpu_rgba(picture);
                TreeCrownJobs::Ready r[2];
                if (!img || !grow(*img, round ? 0 : 1, r[0].vs, r[0].is, r[0].few, r[0].half)) return;
                r[1].second = !round && grow(*img, 2, r[1].vs, r[1].is, r[1].few, r[1].half);
                std::lock_guard<std::mutex> lk(jobs->mu);
                for (int k = 1; k >= 0; --k) { // (the last of the list is taken first)
                    r[k].name = name, r[k].round = round;
                    if (k == 0 || r[k].second) jobs->ready.push_back(std::move(r[k]));
                }
            } catch (const std::exception& e) {
                omsi::log::warn(std::string("tree crown: ") + e.what());
            }
        },
        omsi::JobSystem::Priority::Low);
}

void HelloO3dRenderer::grow_tree_crown(std::size_t chunk_index, const std::filesystem::path& picture) {
    if (!impl_ || gl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& d = *impl_;
    const std::string name = omsi::path_utf8(picture.lexically_normal());
    d.tree_crown_of[d.mesh_chunks[chunk_index].vertex_buffer_view.BufferLocation] = name;
    if (!d.tree_crowns.emplace(name, nullptr).second) return; // (there, or being made)
    grow_one(d, name, picture);
}

void HelloO3dRenderer::set_chunk_tree_seed(std::size_t chunk_index, std::int32_t object_id) {
    if (impl_ && chunk_index < impl_->mesh_chunks.size()) impl_->mesh_chunks[chunk_index].tree_seed = object_id;
}

// Turned, stretched and leaning in a way of its own; its foot stays where it is.
DirectX::XMFLOAT4X4 tree_own_shape(const GpuMeshChunk& c) {
    DirectX::XMFLOAT4X4 w = c.local_world_transposed;
    if (c.tree_seed == 0) return w;
    Rng r{(static_cast<std::uint32_t>(c.tree_seed) * 2654435761u) | 1u};
    r(), r();
    const float a = r() * 6.2831853f, sx = 0.92f + 0.16f * r(), sy = 0.92f + 0.16f * r(), sz = 0.95f + 0.08f * r();
    const float lx = (r() - 0.5f) * 0.1f, ly = (r() - 0.5f) * 0.1f, ca = std::cos(a), sa = std::sin(a);
    // (the local axes' images, one a column)
    const float m[3][3] = {{ca * sx, sa * sx, 0.f}, {-sa * sy, ca * sy, 0.f}, {lx, ly, sz}};
    for (int k = 0; k < 3; ++k) {
        const float x = w.m[k][0], y = w.m[k][1], z = w.m[k][2];
        for (int q = 0; q < 3; ++q) w.m[k][q] = m[q][0] * x + m[q][1] * y + m[q][2] * z;
    }
    return w;
}

// Before a frame is recorded: at most two finished crowns go to the card.
void HelloO3dRenderer::plant_tree_crowns() {
    if (!impl_) return;
    auto& d = *impl_;
    if (d.bus_boxes > 0 && !d.bent_boards && begin_proc_upload()) { // (the first time the bus goes out)
        std::vector<omsi::o3d::Vertex> vs;
        std::vector<std::uint32_t> is;
        boards_in_pieces(vs, is);
        auto c = std::make_shared<HelloO3dRenderer::Impl::TreeCrown>();
        proc_upload_into_chunk(d, c->mesh, vs.data(), static_cast<std::uint32_t>(vs.size()), is.data(), static_cast<std::uint32_t>(is.size()));
        c->all = c->half = c->few = static_cast<std::uint32_t>(is.size());
        d.bent_boards = std::move(c);
    }
    if (d.tree_crown_jobs && d.tree_shapes_made != d.gfx.tree_shapes) { // (the setting: all of them anew)
        d.tree_shapes_made = d.gfx.tree_shapes;
        d.tree_crowns_old.clear();
        for (auto& [name, crown] : d.tree_crowns) {
            if (crown) d.tree_crowns_old.push_back(std::move(crown));
            crown = nullptr;
            grow_one(d, name, omsi::text_path(name));
        }
    }
    if (!d.tree_crown_jobs) return;
    for (int n = 0; n < 2; ++n) {
        TreeCrownJobs::Ready r;
        {
            std::lock_guard<std::mutex> lk(d.tree_crown_jobs->mu);
            if (d.tree_crown_jobs->ready.empty()) return;
            if (!begin_proc_upload()) return;
            r = std::move(d.tree_crown_jobs->ready.back());
            d.tree_crown_jobs->ready.pop_back();
        }
        if (r.round == d.tree_shapes_made) continue; // (from before the setting changed)
        auto c = std::make_shared<HelloO3dRenderer::Impl::TreeCrown>();
        proc_upload_into_chunk(d, c->mesh, r.vs.data(), static_cast<std::uint32_t>(r.vs.size()), r.is.data(), static_cast<std::uint32_t>(r.is.size()));
        c->all = static_cast<std::uint32_t>(r.is.size());
        c->half = r.half;
        c->few = r.few;
        if (auto& first = d.tree_crowns[r.name]; r.second) {
            if (first) first->other = std::move(c);
        } else {
            first = std::move(c);
        }
        scene_dirty(d, "tree crown");
        static int s_said = 0;
        if (s_said++ < 6)
            omsi::log::info("tree crown: " + r.name.substr(r.name.find_last_of("\\/") + 1) + " " + std::to_string(r.is.size() / 3) + " triangles");
    }
}

} // namespace omsi::gfx::dx12
