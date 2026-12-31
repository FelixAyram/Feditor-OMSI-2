#include "gfx/gl/gl_mirror.hpp"

#include "gfx/gl/gl_api.hpp"
#include "omsi/logger.hpp"

#include <windows.h>
#include <d3d12.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>

namespace omsi::gfx::gl::mirror {
namespace {

std::atomic<bool> g_enabled{false};
std::mutex g_mu;
// The dead lists have their own: the last reference to a texture often goes while g_mu is held (a descriptor slot written
// over), and its destructor taking g_mu again closed the editor. Never take g_mu with this one held.
std::mutex g_dead_mu;
std::unordered_map<const void*, std::weak_ptr<Tex>> g_by_resource; // (alive while a descriptor or upload holds it)
std::unordered_map<std::uint64_t, TexRef> g_by_cpu;
struct Heap {
    std::uint64_t cpu = 0, gpu = 0;
    std::uint32_t count = 0, inc = 0;
};
std::vector<Heap> g_heaps;
struct PendingTex {
    TexRef tex;
    std::uint32_t gl_format = 0; // 0 = RGBA8, else a compressed internal format
    std::uint32_t levels = 0;
    std::uint32_t block_bytes = 0;
    std::vector<std::vector<std::uint8_t>> mips;
};
std::deque<PendingTex> g_pending_tex;
std::deque<std::weak_ptr<Mesh>> g_pending_mesh;
std::vector<unsigned> g_dead_tex, g_dead_buf, g_dead_vao;
std::atomic<std::uint64_t> g_tex_bytes{0};
DWORD g_gl_thread = 0;

bool on_gl_thread() { return g_gl_thread != 0 && GetCurrentThreadId() == g_gl_thread; }

std::uint32_t gl_bc_format(std::uint32_t dxgi) {
    switch (dxgi) {
    case DXGI_FORMAT_BC1_UNORM: return GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
    case DXGI_FORMAT_BC1_UNORM_SRGB: return 0x8C4D;
    case DXGI_FORMAT_BC2_UNORM: return GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
    case DXGI_FORMAT_BC2_UNORM_SRGB: return 0x8C4E;
    case DXGI_FORMAT_BC3_UNORM: return GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
    case DXGI_FORMAT_BC3_UNORM_SRGB: return 0x8C4F;
    case DXGI_FORMAT_BC4_UNORM: return GL_COMPRESSED_RED_RGTC1;
    case DXGI_FORMAT_BC5_UNORM: return GL_COMPRESSED_RG_RGTC2;
    case DXGI_FORMAT_BC7_UNORM: return GL_COMPRESSED_RGBA_BPTC_UNORM;
    case DXGI_FORMAT_BC7_UNORM_SRGB: return 0x8E8D;
    default: return 0;
    }
}

void upload_tex(PendingTex& p) {
    auto& t = *p.tex;
    GLuint id = 0;
    GenTextures(1, &id);
    BindTexture(GL_TEXTURE_2D, id);
    PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    std::uint64_t bytes = 0;
    for (std::uint32_t m = 0; m < p.levels; ++m) {
        const GLsizei w = static_cast<GLsizei>((std::max)(1u, t.width >> m));
        const GLsizei h = static_cast<GLsizei>((std::max)(1u, t.height >> m));
        const auto& data = p.mips[m];
        if (p.gl_format == 0)
            TexImage2D(GL_TEXTURE_2D, static_cast<GLint>(m), GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
        else
            CompressedTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(m), p.gl_format, w, h, 0,
                                 static_cast<GLsizei>(data.size()), data.data());
        bytes += data.size();
    }
    TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(p.levels > 0 ? p.levels - 1 : 0));
    TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, p.levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    TexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, 4.f);
    if (p.gl_format == GL_COMPRESSED_RED_RGTC1) {
        // BC4: greyscale like the D3D12 SRV's component mapping (R into RGB, alpha 1)
        constexpr GLenum kSwzR = 0x8E42, kSwzG = 0x8E43, kSwzB = 0x8E44, kSwzA = 0x8E45, kRed = 0x1903;
        TexParameteri(GL_TEXTURE_2D, kSwzG, kRed);
        TexParameteri(GL_TEXTURE_2D, kSwzB, kRed);
        TexParameteri(GL_TEXTURE_2D, kSwzA, GL_ONE);
        (void)kSwzR;
    }
    BindTexture(GL_TEXTURE_2D, 0);
    t.id = id;
    t.ready = true;
    g_tex_bytes += bytes;
}

void upload_mesh(Mesh& m) {
    GLuint vao = 0, bufs[2]{};
    GenVertexArrays(1, &vao);
    GenBuffers(2, bufs);
    BindVertexArray(vao);
    BindBuffer(GL_ARRAY_BUFFER, bufs[0]);
    BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m.vdata.size()), m.vdata.data(), GL_STATIC_DRAW);
    BindBuffer(GL_ELEMENT_ARRAY_BUFFER, bufs[1]);
    BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(m.idata.size()), m.idata.data(), GL_STATIC_DRAW);
    EnableVertexAttribArray(0);
    VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<const void*>(0));
    EnableVertexAttribArray(1);
    VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<const void*>(12));
    EnableVertexAttribArray(2);
    VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<const void*>(24));
    BindVertexArray(0);
    m.vao = vao;
    m.vbo = bufs[0];
    m.ibo = bufs[1];
    m.index_count = static_cast<std::uint32_t>(m.idata.size() / 4);
    m.ready = true;
    std::vector<std::uint8_t>().swap(m.vdata);
    std::vector<std::uint8_t>().swap(m.idata);
}

TexRef new_tex(const void* resource, std::uint32_t w, std::uint32_t h) {
    auto t = std::make_shared<Tex>();
    t->width = w;
    t->height = h;
    g_by_resource[resource] = t; // (a recycled resource address: the new texture replaces the old)
    return t;
}

} // namespace

Tex::~Tex() {
    if (id) {
        std::lock_guard<std::mutex> lk(g_dead_mu);
        g_dead_tex.push_back(id);
    }
}
Mesh::~Mesh() {
    if (vao || vbo || ibo) {
        std::lock_guard<std::mutex> lk(g_dead_mu);
        if (vao) g_dead_vao.push_back(vao);
        if (vbo) g_dead_buf.push_back(vbo);
        if (ibo) g_dead_buf.push_back(ibo);
    }
}

bool enabled() { return g_enabled.load(std::memory_order_relaxed); }
void set_enabled(bool on) {
    g_enabled = on;
    if (on) g_gl_thread = GetCurrentThreadId();
}

void register_rgba(const void* resource, std::uint32_t width, std::uint32_t height,
                   const std::vector<std::vector<std::uint8_t>>& mips, std::uint32_t levels) {
    if (!enabled() || !resource || width == 0 || height == 0 || levels == 0 || mips.size() < levels) return;
    PendingTex p;
    p.levels = levels;
    p.mips.assign(mips.begin(), mips.begin() + levels);
    std::lock_guard<std::mutex> lk(g_mu);
    p.tex = new_tex(resource, width, height);
    g_pending_tex.push_back(std::move(p));
}

void register_bc(const void* resource, std::uint32_t dxgi_format, std::uint32_t width, std::uint32_t height,
                 const std::uint8_t* blocks, std::uint32_t levels, std::uint32_t block_bytes) {
    if (!enabled() || !resource || !blocks || width == 0 || height == 0 || levels == 0) return;
    PendingTex p;
    p.gl_format = gl_bc_format(dxgi_format);
    if (!p.gl_format) return;
    p.levels = levels;
    p.block_bytes = block_bytes;
    const std::uint8_t* src = blocks;
    for (std::uint32_t m = 0; m < levels; ++m) {
        const std::uint32_t w = (std::max)(1u, width >> m), h = (std::max)(1u, height >> m);
        const std::size_t n = static_cast<std::size_t>((w + 3u) / 4u) * ((h + 3u) / 4u) * block_bytes;
        p.mips.emplace_back(src, src + n);
        src += n;
    }
    std::lock_guard<std::mutex> lk(g_mu);
    p.tex = new_tex(resource, width, height);
    g_pending_tex.push_back(std::move(p));
}

void on_srv(std::uint64_t cpu_ptr, const void* resource) {
    if (!enabled()) return;
    std::lock_guard<std::mutex> lk(g_mu);
    const auto it = g_by_resource.find(resource);
    TexRef t = it == g_by_resource.end() ? nullptr : it->second.lock();
    if (!t) g_by_cpu.erase(cpu_ptr);
    else g_by_cpu[cpu_ptr] = std::move(t);
}

void on_copy(std::uint64_t dst_cpu, std::uint64_t src_cpu, std::uint32_t count, std::uint32_t increment) {
    if (!enabled()) return;
    std::lock_guard<std::mutex> lk(g_mu);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint64_t s = src_cpu + static_cast<std::uint64_t>(i) * increment;
        const std::uint64_t d = dst_cpu + static_cast<std::uint64_t>(i) * increment;
        const auto it = g_by_cpu.find(s);
        if (it == g_by_cpu.end()) g_by_cpu.erase(d);
        else g_by_cpu[d] = it->second;
    }
}

void add_heap(std::uint64_t cpu_start, std::uint64_t gpu_start, std::uint32_t count, std::uint32_t increment) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_heaps.push_back({cpu_start, gpu_start, count, increment});
}

TexRef tex_for_cpu(std::uint64_t cpu_ptr) {
    std::lock_guard<std::mutex> lk(g_mu);
    const auto it = g_by_cpu.find(cpu_ptr);
    return it == g_by_cpu.end() ? nullptr : it->second;
}

TexRef tex_for_gpu(std::uint64_t gpu_ptr) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (const auto& h : g_heaps) {
        if (gpu_ptr < h.gpu || gpu_ptr >= h.gpu + static_cast<std::uint64_t>(h.count) * h.inc) continue;
        const auto it = g_by_cpu.find(h.cpu + (gpu_ptr - h.gpu));
        return it == g_by_cpu.end() ? nullptr : it->second;
    }
    return nullptr;
}

unsigned imgui_texture(std::uint64_t id) {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        bool in_heap = false;
        for (const auto& h : g_heaps)
            if (id >= h.gpu && id < h.gpu + static_cast<std::uint64_t>(h.count) * h.inc) in_heap = true;
        if (!in_heap) return static_cast<unsigned>(id);
    }
    const auto t = tex_for_gpu(id);
    return (t && t->ready) ? t->id : 0u;
}

MeshRef make_mesh(const void* vertices, std::uint32_t vertex_bytes, const void* indices, std::uint32_t index_bytes) {
    if (!enabled() || !vertices || !indices || vertex_bytes == 0 || index_bytes == 0) return nullptr;
    auto m = std::make_shared<Mesh>();
    const auto* v = static_cast<const std::uint8_t*>(vertices);
    const auto* i = static_cast<const std::uint8_t*>(indices);
    m->vdata.assign(v, v + vertex_bytes);
    m->idata.assign(i, i + index_bytes);
    m->index_count = index_bytes / 4;
    if (on_gl_thread()) {
        upload_mesh(*m);
    } else {
        std::lock_guard<std::mutex> lk(g_mu);
        g_pending_mesh.push_back(m);
    }
    return m;
}

bool ensure_mesh(Mesh& m) {
    if (!m.ready && !m.vdata.empty()) upload_mesh(m);
    return m.ready;
}

void pump(double budget_ms) {
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<unsigned> dt, db, dv;
    std::deque<std::weak_ptr<Mesh>> meshes;
    {
        std::lock_guard<std::mutex> lk(g_dead_mu);
        dt.swap(g_dead_tex);
        db.swap(g_dead_buf);
        dv.swap(g_dead_vao);
    }
    {
        std::lock_guard<std::mutex> lk(g_mu);
        meshes.swap(g_pending_mesh);
    }
    if (!dt.empty()) DeleteTextures(static_cast<GLsizei>(dt.size()), dt.data());
    if (!db.empty()) DeleteBuffers(static_cast<GLsizei>(db.size()), db.data());
    if (!dv.empty()) DeleteVertexArrays(static_cast<GLsizei>(dv.size()), dv.data());
    static unsigned s_prune = 0;
    if (++s_prune % 600 == 0) {
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto it = g_by_resource.begin(); it != g_by_resource.end();)
            it = it->second.expired() ? g_by_resource.erase(it) : std::next(it);
    }
    for (auto& w : meshes)
        if (auto m = w.lock()) ensure_mesh(*m);
    for (;;) {
        PendingTex p;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            if (g_pending_tex.empty()) break;
            p = std::move(g_pending_tex.front());
            g_pending_tex.pop_front();
        }
        if (p.tex.use_count() > 1) upload_tex(p); // (nobody kept it: a replaced texture, skip)
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() > budget_ms)
            break;
    }
}

std::size_t pending_textures() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_pending_tex.size();
}
std::uint64_t gl_texture_bytes() { return g_tex_bytes.load(); }

void srv_create(void* device, void* resource, const void* desc, std::uint64_t cpu_ptr) {
    auto* dev = static_cast<ID3D12Device*>(device);
    D3D12_CPU_DESCRIPTOR_HANDLE h{};
    h.ptr = static_cast<SIZE_T>(cpu_ptr);
    dev->CreateShaderResourceView(static_cast<ID3D12Resource*>(resource),
                                  static_cast<const D3D12_SHADER_RESOURCE_VIEW_DESC*>(desc), h);
    if (enabled()) on_srv(cpu_ptr, resource);
}

void srv_copy(void* device, std::uint32_t count, std::uint64_t dst_cpu, std::uint64_t src_cpu, int heap_type) {
    auto* dev = static_cast<ID3D12Device*>(device);
    D3D12_CPU_DESCRIPTOR_HANDLE d{}, s{};
    d.ptr = static_cast<SIZE_T>(dst_cpu);
    s.ptr = static_cast<SIZE_T>(src_cpu);
    dev->CopyDescriptorsSimple(count, d, s, static_cast<D3D12_DESCRIPTOR_HEAP_TYPE>(heap_type));
    if (enabled() && heap_type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) {
        static const UINT inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        on_copy(dst_cpu, src_cpu, count, inc);
    }
}

} // namespace omsi::gfx::gl::mirror
