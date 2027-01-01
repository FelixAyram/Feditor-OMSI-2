#pragma once

#include "omsi/path_utf8.hpp"
#include "omsi/o3d_format.hpp"
#include "o3d/o3d_loader.hpp"

#include <memory>
#include <mutex>
#include <string>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace omsi::o3d {

// A mesh's triangles by material (ascending, in the file's order within one), wound as they are drawn.
struct PreparedTriangles {
    struct Run {
        std::uint16_t material = 0;
        std::uint32_t start = 0, count = 0; // (indices)
    };
    std::vector<std::uint32_t> indices;
    std::vector<Run> runs;
};

[[nodiscard]] inline PreparedTriangles prepare_o3d_triangles(const NativeMesh& mesh) {
    PreparedTriangles out;
    const bool flip = o3d_draw_matrix_flips_winding(mesh); // (0x79: the Y/Z swap turns them round)
    const auto sort_in = [&](const auto& tris) {
        const std::size_t n = (std::min)(static_cast<std::size_t>(mesh.triangle_count), static_cast<std::size_t>(tris.size()));
        std::map<std::uint16_t, std::uint32_t> at; // material -> its triangles, then where its next one goes
        for (std::size_t t = 0; t < n;) { // (they come in runs of one material)
            const std::uint16_t m = tris[t].material;
            std::size_t e = t + 1;
            while (e < n && tris[e].material == m) ++e;
            at[m] += static_cast<std::uint32_t>(e - t);
            t = e;
        }
        std::uint32_t start = 0;
        for (auto& [m, count] : at) {
            out.runs.push_back({m, start, count * 3u});
            const std::uint32_t c = count;
            count = start;
            start += c * 3u;
        }
        out.indices.resize(start);
        for (std::size_t t = 0; t < n;) {
            const std::uint16_t m = tris[t].material;
            std::uint32_t& next = at[m];
            for (; t < n && tris[t].material == m; ++t, next += 3u) {
                out.indices[next] = tris[t].i0;
                out.indices[next + 1u] = flip ? tris[t].i2 : tris[t].i1;
                out.indices[next + 2u] = flip ? tris[t].i1 : tris[t].i2;
            }
        }
    };
    if (mesh.long_triangle_indices) sort_in(mesh.triangle_u32_span());
    else sort_in(mesh.triangle_u16_span());
    return out;
}

// Process-wide GPU-ready vertex blobs (decrypt + 0x79 remap). Main thread copies; workers fill.
class PreparedVertexCache {
public:
    static PreparedVertexCache& instance() {
        static PreparedVertexCache c;
        return c;
    }

    [[nodiscard]] static std::string key_of(const std::filesystem::path& p) {
        return omsi::path_utf8(p.lexically_normal());
    }

    [[nodiscard]] const std::vector<Vertex>* try_get(const std::filesystem::path& p) const {
        const auto k = key_of(p);
        std::lock_guard<std::mutex> lk(mu_);
        const auto it = map_.find(k);
        if (it == map_.end()) return nullptr;
        return it->second.get();
    }

    [[nodiscard]] bool ready(const std::filesystem::path& p) const { return try_get(p) != nullptr; }

    [[nodiscard]] bool failed(const std::filesystem::path& p) const {
        if (p.empty()) return true;
        const auto k = key_of(p);
        std::lock_guard<std::mutex> lk(mu_);
        return failed_.count(k) != 0;
    }

    void store(const std::filesystem::path& p, std::vector<Vertex> verts) {
        if (p.empty() || verts.empty()) return;
        auto sp = std::make_shared<std::vector<Vertex>>(std::move(verts));
        const auto k = key_of(p);
        std::lock_guard<std::mutex> lk(mu_);
        // (the first one stays: the main thread may be reading it while a worker comes with the same file)
        if (auto& slot = map_[k]; !slot) slot = std::move(sp);
        failed_.erase(k);
        inflight_.erase(k);
    }

    // The large meshes' triangles, sorted on the worker (25-50 ms of a frame for the largest): taken by its one upload.
    void triangles_ahead(const std::filesystem::path& p, const NativeMesh& mesh) {
        if (mesh.triangle_count < 3000u) {
            read_triangles(mesh);
            return;
        }
        auto tri = prepare_o3d_triangles(mesh);
        const std::size_t bytes = tri.indices.size() * sizeof(std::uint32_t);
        const auto k = key_of(p);
        std::lock_guard<std::mutex> lk(mu_);
        if (tri_bytes_ + bytes > (96u << 20)) { // (never asked for: only copies of them were drawn)
            tris_.clear();
            tri_bytes_ = 0;
        }
        if (tris_.try_emplace(k, std::move(tri)).second) tri_bytes_ += bytes;
    }

    [[nodiscard]] PreparedTriangles take_triangles(const std::filesystem::path& p, const NativeMesh& mesh) {
        if (mesh.triangle_count >= 3000u) {
            const auto k = key_of(p);
            std::lock_guard<std::mutex> lk(mu_);
            if (const auto it = tris_.find(k); it != tris_.end()) {
                PreparedTriangles out = std::move(it->second);
                tri_bytes_ -= (std::min)(tri_bytes_, out.indices.size() * sizeof(std::uint32_t));
                tris_.erase(it);
                if (out.indices.size() == static_cast<std::size_t>(mesh.triangle_count) * 3u) return out;
            }
        }
        return prepare_o3d_triangles(mesh);
    }

    // The file is only mapped: its triangles come off the disk when they are first looked at, which was on the main
    // thread, page by page (40-230 ms for one large mesh). Looked at here, on the worker.
    static void read_triangles(const NativeMesh& mesh) {
        const auto touch = [](const void* data, std::size_t bytes) {
            const auto* p = static_cast<const volatile unsigned char*>(data);
            if (!p || bytes == 0) return;
            unsigned sum = 0;
            for (std::size_t i = 0; i < bytes; i += 4096) sum += p[i];
            sum += p[bytes - 1];
            (void)sum;
        };
        if (mesh.long_triangle_indices)
            touch(mesh.triangles.data, mesh.triangle_u32_span().size_bytes());
        else
            touch(mesh.triangles.data, mesh.triangle_u16_span().size_bytes());
    }

    void ensure(const MappedO3D& mapped) {
        if (!mapped.valid()) return;
        if (try_get(mapped.path())) return;
        std::vector<Vertex> v;
        prepare_o3d_mesh_vertices_for_gpu(mapped.mesh(), v);
        if (v.empty()) {
            const auto k = key_of(mapped.path());
            std::lock_guard<std::mutex> lk(mu_);
            failed_.insert(k);
            inflight_.erase(k);
            return;
        }
        store(mapped.path(), std::move(v));
    }

    void ensure_path(const std::filesystem::path& p) {
        if (p.empty()) return;
        const auto k = key_of(p);
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (map_.count(k) || failed_.count(k)) return;
            if (!inflight_.insert(k).second) return;
        }
        bool ok = false;
        try {
            const auto m = load_mapped_shared(p);
            if (m && m->valid()) {
                std::vector<Vertex> v;
                prepare_o3d_mesh_vertices_for_gpu(m->mesh(), v);
                if (!v.empty()) {
                    triangles_ahead(p, m->mesh()); // (before the vertices are there: those say that it can go up)
                    store(p, std::move(v));
                    ok = true;
                }
            }
        } catch (...) { // (a file that throws has failed: left in flight it was waited for without end)
        }
        if (!ok) {
            std::lock_guard<std::mutex> lk(mu_);
            inflight_.erase(k);
            failed_.insert(k);
        }
    }

    // a file rewritten on disk (Edit mesh .o3d save): its next upload prepares it again
    void erase(const std::filesystem::path& p) {
        const auto k = key_of(p);
        std::lock_guard<std::mutex> lk(mu_);
        map_.erase(k);
        failed_.erase(k);
        if (const auto it = tris_.find(k); it != tris_.end()) {
            tri_bytes_ -= (std::min)(tri_bytes_, it->second.indices.size() * sizeof(std::uint32_t));
            tris_.erase(it);
        }
    }

    // Leaving a map: everything goes. Main thread, with no upload under way (try_get hands out plain pointers).
    void clear() {
        std::unordered_map<std::string, std::shared_ptr<std::vector<Vertex>>> old;
        std::lock_guard<std::mutex> lk(mu_);
        old.swap(map_);
        failed_.clear();
        tris_.clear();
        tri_bytes_ = 0;
    }

    [[nodiscard]] std::size_t bytes() const {
        std::lock_guard<std::mutex> lk(mu_);
        std::size_t n = 0;
        for (const auto& kv : map_) n += kv.second->capacity() * sizeof(Vertex);
        return n;
    }

    // files that failed may exist now (co-op: received from the host into RAM)
    void clear_failed() {
        std::lock_guard<std::mutex> lk(mu_);
        failed_.clear();
    }

private:
    mutable std::mutex mu_;
    std::unordered_map<std::string, std::shared_ptr<std::vector<Vertex>>> map_;
    std::unordered_set<std::string> failed_;
    std::unordered_set<std::string> inflight_;
    std::unordered_map<std::string, PreparedTriangles> tris_; // (under mu_, as their size)
    std::size_t tri_bytes_ = 0;
};

inline PreparedVertexCache& prepared_vertex_cache() { return PreparedVertexCache::instance(); }

} // namespace omsi::o3d
