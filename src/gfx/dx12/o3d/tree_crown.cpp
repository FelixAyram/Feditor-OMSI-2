// Trees with a real crown. OMSI draws a tree as its picture on two crossed boards: flat from everywhere. Here that same
// picture is turned round its stem: a round trunk and some ten thousand small leaves standing in the volume the
// outline sweeps, each showing the bit of the picture that lies at its place - so every kind keeps its colours and its
// shape. One mesh a picture, made on a worker and shared by all its trees; those near the camera draw it (draw.cpp),
// the far ones and the shadows stay with the boards.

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

// In the boards' own unit space: 1 wide, 1 high, the root at the origin; uv (0, 0) = top left of the picture.
bool grow(const CpuRgbaImage& img, std::vector<omsi::o3d::Vertex>& vs, std::vector<std::uint32_t>& is, std::uint32_t& few, std::uint32_t& half) {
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
    if (base > kH * 6 / 10) base = 0;

    const auto vert = [&](V3 p, V3 n, float u, float v) {
        omsi::o3d::Vertex o{};
        o.position[0] = p.x, o.position[1] = p.y, o.position[2] = p.z;
        o.normal[0] = n.x, o.normal[1] = n.y, o.normal[2] = n.z;
        o.uv[0] = (std::clamp)(u, 0.002f, 0.998f), o.uv[1] = (std::clamp)(v, 0.002f, 0.998f);
        vs.push_back(o);
    };
    // the trunk: as thick as the picture's, thinner on its way up into the crown
    if (base >= 4) {
        std::vector<float> thick, mid;
        for (int y = base / 8; y < base * 3 / 4; ++y) {
            if (left[y] + right[y] <= 0.f) continue;
            int a = kW, b = -1;
            for (int x = 0; x < kW; ++x)
                if (solid(x, y)) a = (std::min)(a, x), b = x;
            thick.push_back(static_cast<float>(b - a + 1) * 0.5f / kW);
            mid.push_back(static_cast<float>(a + b + 1) * 0.5f / kW);
        }
        if (!thick.empty()) {
            std::sort(thick.begin(), thick.end());
            std::sort(mid.begin(), mid.end());
            const float r0 = (std::clamp)(thick[thick.size() / 2], 0.006f, 0.09f), um = mid[mid.size() / 2];
            const float zb = static_cast<float>(base) / kH, zt = zb + (static_cast<float>(top) / kH - zb) * 0.45f;
            constexpr int kRings = 6, kSides = 8;
            const auto first = static_cast<std::uint32_t>(vs.size());
            for (int k = 0; k < kRings; ++k) {
                const float t = static_cast<float>(k) / (kRings - 1), z = zt * t;
                const float r = r0 * (1.15f - 0.75f * t), pv = 1.f - (z < zb * 0.9f ? z : zb * (0.5f + 0.4f * (1.f - t)));
                for (int s = 0; s <= kSides; ++s) {
                    const float a = 6.2831853f * static_cast<float>(s) / kSides;
                    vert({um - 0.5f + r * std::cos(a), r * std::sin(a), z}, {std::cos(a), std::sin(a), 0.f}, um + r0 * 0.8f * std::cos(a), pv);
                }
            }
            for (std::uint32_t k = 0; k + 1 < kRings; ++k)
                for (std::uint32_t s = 0; s < kSides; ++s) {
                    const std::uint32_t a = first + k * (kSides + 1) + s, b = a + kSides + 1;
                    is.insert(is.end(), {a, a + 1, b + 1, a, b + 1, b});
                }
        }
    }
    // the leaves
    std::vector<float> row_sum;
    float sum = 0.f;
    for (int y = base; y <= top; ++y) {
        const float r = 0.5f * (left[y] + right[y]);
        sum += r * r + 0.15f * widest * r; // (narrow ends get their share too)
        row_sum.push_back(sum);
    }
    if (sum <= 0.f) return false;
    Rng rnd{0x9E3779B9u ^ static_cast<std::uint32_t>(filled * 7919 + top)};
    const float zc = (static_cast<float>(base) + static_cast<float>(top)) * 0.5f / kH, zr = (std::max)(0.05f, static_cast<float>(top - base) * 0.5f / kH);
    for (int n = 0, made = 0; n < kLeaves * 6 && made < kLeaves; ++n) {
        const float pick = rnd() * sum;
        const int row = base + static_cast<int>(std::lower_bound(row_sum.begin(), row_sum.end(), pick) - row_sum.begin());
        const float ang = rnd() * 6.2831853f, ca = std::cos(ang), sa = std::sin(ang);
        const bool to_right = ca >= 0.f;
        const float reach = to_right ? right[(std::min)(row, top)] : left[(std::min)(row, top)];
        // (round it goes from the one side's reach to the other's, no step where they meet)
        const float round = reach * std::fabs(ca) + 0.5f * (left[(std::min)(row, top)] + right[(std::min)(row, top)]) * (1.f - std::fabs(ca));
        if (round <= 0.f || reach <= 0.f) continue;
        const bool big = made < kBig, leaf = made >= kMid;
        const float part = big ? 0.82f * std::sqrt(rnd()) : leaf ? 0.55f + 0.48f * std::sqrt(rnd()) : std::pow(rnd(), 0.4f), rho = round * part;
        const float z = (static_cast<float>(row) + rnd()) / kH;
        const float u = 0.5f + (to_right ? 1.f : -1.f) * reach * part, v = 1.f - z;
        if (!solid(static_cast<int>(u * kW), static_cast<int>(z * kH))) continue;
        const V3 at{rho * ca, rho * sa, z};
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

} // namespace

struct TreeCrownJobs {
    struct Ready {
        std::string name;
        std::vector<omsi::o3d::Vertex> vs;
        std::vector<std::uint32_t> is;
        std::uint32_t few = 0, half = 0;
    };
    std::mutex mu;
    std::vector<Ready> ready;
};

void HelloO3dRenderer::grow_tree_crown(std::size_t chunk_index, const std::filesystem::path& picture) {
    if (!impl_ || gl_ || chunk_index >= impl_->mesh_chunks.size()) return;
    auto& d = *impl_;
    const std::string name = picture.lexically_normal().string();
    d.tree_crown_of[d.mesh_chunks[chunk_index].vertex_buffer_view.BufferLocation] = name;
    if (!d.tree_crowns.emplace(name, nullptr).second) return; // (there, or being made)
    if (!d.tree_crown_jobs) d.tree_crown_jobs = std::make_shared<TreeCrownJobs>();
    omsi::JobSystem::global().submit(
        [name, picture, jobs = d.tree_crown_jobs]() {
            try {
                const auto img = load_image_cpu_rgba(picture);
                TreeCrownJobs::Ready r;
                r.name = name;
                if (!img || !grow(*img, r.vs, r.is, r.few, r.half)) return;
                std::lock_guard<std::mutex> lk(jobs->mu);
                jobs->ready.push_back(std::move(r));
            } catch (const std::exception& e) {
                omsi::log::warn(std::string("tree crown: ") + e.what());
            }
        },
        omsi::JobSystem::Priority::Low);
}

// Before a frame is recorded: at most two finished crowns go to the card.
void HelloO3dRenderer::plant_tree_crowns() {
    if (!impl_ || !impl_->tree_crown_jobs) return;
    auto& d = *impl_;
    for (int n = 0; n < 2; ++n) {
        TreeCrownJobs::Ready r;
        {
            std::lock_guard<std::mutex> lk(d.tree_crown_jobs->mu);
            if (d.tree_crown_jobs->ready.empty()) return;
            if (!begin_proc_upload()) return;
            r = std::move(d.tree_crown_jobs->ready.back());
            d.tree_crown_jobs->ready.pop_back();
        }
        auto c = std::make_shared<HelloO3dRenderer::Impl::TreeCrown>();
        proc_upload_into_chunk(d, c->mesh, r.vs.data(), static_cast<std::uint32_t>(r.vs.size()), r.is.data(), static_cast<std::uint32_t>(r.is.size()));
        c->all = static_cast<std::uint32_t>(r.is.size());
        c->half = r.half;
        c->few = r.few;
        d.tree_crowns[r.name] = std::move(c);
        scene_dirty(d, "tree crown");
        static int s_said = 0;
        if (s_said++ < 6)
            omsi::log::info("tree crown: " + r.name.substr(r.name.find_last_of("\\/") + 1) + " " + std::to_string(r.is.size() / 3) + " triangles");
    }
}

} // namespace omsi::gfx::dx12
