#pragma once

#ifndef _WIN32
#include "gfx/common/texture_files.hpp" // (only what needs no graphics card)
#else



#include <d3d12.h>
#include <cstdint>
#include <filesystem>
#include <functional>

#include <optional>
#include <string>

#include <string_view>

#include <vector>

#include <wrl/client.h>



namespace omsi::gfx::dx12 {



using Microsoft::WRL::ComPtr;



struct Dx12Texture {

    ComPtr<ID3D12Resource> resource;

    // Upload heap must outlive ExecuteCommandLists for the copy that uses it.

    ComPtr<ID3D12Resource> upload_staging;

    D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu{};

    std::uint32_t width = 0;

    std::uint32_t height = 0;

    bool valid = false;

};



// Texture search (only):
//   {sco|sli_dir}\texture\{name.dds|name.orig}
//   for .o3d: {sco_dir}\texture\… (parent of model\), never model\
//   last: {omsi_root}\texture\{name.dds|name.orig}

[[nodiscard]] std::optional<std::filesystem::path> resolve_texture_path(
    const std::filesystem::path& base_file_path, std::string_view texture_name,
    const std::filesystem::path& omsi_root = {});

/// Base texture\ only (no season/night) — catalog thumbs and fixed UI previews.
[[nodiscard]] std::optional<std::filesystem::path> resolve_texture_path_day(
    const std::filesystem::path& base_file_path, std::string_view texture_name,
    const std::filesystem::path& omsi_root = {});

/// A placed object's: as above from its .o3d; only what is nowhere there, from its .sco (in its texture folder, or beside it).
[[nodiscard]] std::optional<std::filesystem::path> resolve_object_texture(const std::filesystem::path& mesh, const std::filesystem::path& sco,
                                                                          std::string_view texture_name);

/// Re-pick season folder for an already-resolved albedo path (never texture\night).
[[nodiscard]] std::optional<std::filesystem::path> resolve_season_rebind(
    const std::filesystem::path& current_resolved);



[[nodiscard]] Dx12Texture load_texture_wic(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list,

                                           D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,

                                           D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu,

                                           const std::filesystem::path& path);



[[nodiscard]] Dx12Texture load_texture_dds(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list,
                                             D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                                             D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu,
                                             const std::filesystem::path& path);

// Dispatches to DDS (DXT) or WIC (BMP/PNG/JPG).
[[nodiscard]] Dx12Texture load_texture_file(ID3D12Device* device, ID3D12GraphicsCommandList* cmd_list,
                                            D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu,
                                            D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu,
                                            const std::filesystem::path& path);

// OMSI [texmax256]: cap longest edge (0 = off). Scenery only; call before map GPU upload.
void set_texture_max_edge(std::uint32_t px);
// Skip the N largest mips of BC .dds files that ship a full chain (BeamNG "texture quality"; saves VRAM).
void set_texture_mip_skip(std::uint32_t n);
[[nodiscard]] std::uint32_t texture_mip_skip();
// Virtual files: paths that start with "vfs:" (e.g. "vfs:/assets/materials/x.dds") are served by this provider
// (BeamNG zips) instead of the disk. exists may be null (then read is used).
using VirtualFileExists = bool (*)(const std::string& vpath);
using VirtualFileRead = bool (*)(const std::string& vpath, std::vector<std::uint8_t>& out);
void set_virtual_file_provider(VirtualFileExists exists, VirtualFileRead read);
[[nodiscard]] bool is_virtual_path(const std::filesystem::path& p);
[[nodiscard]] std::uint32_t texture_max_edge();

struct CpuRgbaImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba; // width*height*4 RGBA8
};

// CPU decode for UI thumbnails / GDI preview (BMP/PNG/JPG via WIC, DXT via software decode).
[[nodiscard]] std::optional<CpuRgbaImage> load_image_cpu_rgba(const std::filesystem::path& path);

// A texture's name for the relief list: file name without folder and ending, lower case.
[[nodiscard]] std::string relief_texture_key(const std::filesystem::path& p);
// Normal map (OpenGL style, green up) out of a texture's light and dark; tiles as the texture does. strength 1..7.
bool write_normal_map_png(const std::filesystem::path& src, const std::filesystem::path& dst, float strength);

// Decode TGA/WIC on worker threads so mesh upload only does GPU copy.
// (exact: kept as plain pixels, for the smooth skies and what is no picture at all)
void prefetch_textures_cpu(const std::vector<std::filesystem::path>& paths, bool exact = false);
// Whether a worker has this texture in its hands. start: it is given to one, unless its data is at hand already (false:
// loading it is only an upload now, or nobody could read it).
[[nodiscard]] bool texture_in_work(const std::filesystem::path& path, bool start);

// The same file in the `night` folder beside it, which upload_mesh_gpu puts up with it (empty: none).
[[nodiscard]] std::filesystem::path night_picture_of(const std::filesystem::path& path);
// The device whose texture memory blocks are kept ready ahead of time (null: it is going away).
void set_texture_block_device(ID3D12Device* device);
// Video memory in use and what Windows grants the program now, in MB; blocks alive and the MB handed out in them.
struct TextureMemory {
    std::uint64_t used_mb = 0, budget_mb = 0, blocks = 0, spare = 0;
    std::uint64_t free_mb = 0; // room in the blocks (part of used_mb)
};
[[nodiscard]] TextureMemory texture_memory();
// Textures built on this thread ignore set_texture_max_edge while on (photos shown as they are, as Street View's
// panoramas: at 256 px they were a blur).
void set_thread_ignore_texture_max_edge(bool on);
// The bus one drives: the textures of its folder (below Vehicles) are never made smaller nor lose their largest level,
// whatever the limit and however full the card is. Empty: none. (any file of the bus will do)
void set_texture_whole_vehicle(const std::filesystem::path& any_file);
[[nodiscard]] bool texture_kept_whole(const std::filesystem::path& path);
// While it lives, the textures built and put up on this thread are of this file (see above; those of the other vehicles
// are limited to no less than 1024 px: a whole bus is one picture).
struct TextureOf {
    explicit TextureOf(const std::filesystem::path& path);
    ~TextureOf();
    TextureOf(const TextureOf&) = delete;
    TextureOf& operator=(const TextureOf&) = delete;
private:
    int was_;
};
// Textures put up on this thread keep their largest level however full the card is.
void set_thread_keep_largest_level(bool on);
// 0: room enough, 1: over 78 % of what Windows grants, 2: next to nothing left.
[[nodiscard]] int texture_shortage();
// An empty texture (waiting for its copy) in the shared blocks of video memory.
[[nodiscard]] Microsoft::WRL::ComPtr<ID3D12Resource> make_texture_in_block(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc);
// Hands over the textures put up without their largest level since the last call.
void texture_take_low(const std::function<void(ID3D12Resource*)>& fn);
// Decode one image on the calling thread at full size, one mip, for the next load of that path.
void prefetch_texture_cpu_full_res(const std::filesystem::path& path);



} // namespace omsi::gfx::dx12

#endif // _WIN32
