#pragma once
// OpenGL backend (docs/GFX_BACKENDS.md, "opengl"): the D3D12 renderer keeps owning every resource (on the WARP
// device, which rasterizes nothing), and each texture / mesh it uploads is mirrored here into OpenGL. Texture
// descriptors are followed too (created / copied), so a material's SRV handle finds its GL texture.
// Any thread may register; GL objects are created on the thread that owns the context (pump()).
#include <cstdint>
#include <memory>
#include <vector>

namespace omsi::gfx::gl::mirror {

[[nodiscard]] bool enabled();
void set_enabled(bool on);

struct Tex {
    unsigned id = 0;   // GL name (0 until uploaded)
    bool ready = false;
    std::uint32_t width = 0, height = 0;
    ~Tex();
};
struct Mesh {
    unsigned vao = 0, vbo = 0, ibo = 0;
    bool ready = false;
    std::uint32_t index_count = 0;
    std::vector<std::uint8_t> vdata, idata; // until uploaded
    ~Mesh();
};
using TexRef = std::shared_ptr<Tex>;
using MeshRef = std::shared_ptr<Mesh>;

// Textures (D3D12 upload helpers). `resource` is the ID3D12Resource* the SRVs will be made from.
void register_rgba(const void* resource, std::uint32_t width, std::uint32_t height,
                   const std::vector<std::vector<std::uint8_t>>& mips, std::uint32_t levels);
void register_bc(const void* resource, std::uint32_t dxgi_format, std::uint32_t width, std::uint32_t height,
                 const std::uint8_t* blocks, std::uint32_t levels, std::uint32_t block_bytes);

// Descriptors (CBV_SRV_UAV only).
void on_srv(std::uint64_t cpu_ptr, const void* resource);
void on_copy(std::uint64_t dst_cpu, std::uint64_t src_cpu, std::uint32_t count, std::uint32_t increment);
// A shader-visible heap: lets a GPU handle (what materials and ImGui images keep) find its CPU slot.
void add_heap(std::uint64_t cpu_start, std::uint64_t gpu_start, std::uint32_t count, std::uint32_t increment);
[[nodiscard]] TexRef tex_for_gpu(std::uint64_t gpu_ptr);
[[nodiscard]] TexRef tex_for_cpu(std::uint64_t cpu_ptr);
// ImGui: an ImTextureID that is a D3D12 GPU handle becomes its GL texture (anything else is already a GL name).
[[nodiscard]] unsigned imgui_texture(std::uint64_t id);

// Meshes: 32-byte omsi::o3d::Vertex + uint32 indices.
[[nodiscard]] MeshRef make_mesh(const void* vertices, std::uint32_t vertex_bytes, const void* indices,
                                std::uint32_t index_bytes);

// GL thread: create pending GL objects (meshes first, then textures until `budget_ms`), delete released ones.
void pump(double budget_ms);
// GL thread: upload this mesh now if it is still pending (a draw needs it).
bool ensure_mesh(Mesh& m);
[[nodiscard]] std::size_t pending_textures();
[[nodiscard]] std::uint64_t gl_texture_bytes();

// D3D12 side helpers: SRV creation / descriptor copies that keep the mirror in step. Same arguments as the
// ID3D12Device methods (declared with void* to keep d3d12.h out of this header).
void srv_create(void* device, void* resource, const void* desc, std::uint64_t cpu_ptr);
void srv_copy(void* device, std::uint32_t count, std::uint64_t dst_cpu, std::uint64_t src_cpu, int heap_type);

} // namespace omsi::gfx::gl::mirror
