#pragma once
// Finding and reading texture files without a graphics card: what the portable parts use of dx12_texture.hpp. On Windows
// that header declares them itself (and src/gfx/dx12/texture has them); elsewhere android/native/core/texture_files.cpp.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::gfx::dx12 {

[[nodiscard]] std::optional<std::filesystem::path> resolve_texture_path(const std::filesystem::path& base_file_path,
                                                                        std::string_view texture_name,
                                                                        const std::filesystem::path& omsi_root = {});
[[nodiscard]] std::optional<std::filesystem::path> resolve_texture_path_day(const std::filesystem::path& base_file_path,
                                                                            std::string_view texture_name,
                                                                            const std::filesystem::path& omsi_root = {});
[[nodiscard]] std::optional<std::filesystem::path> resolve_object_texture(const std::filesystem::path& mesh,
                                                                          const std::filesystem::path& sco,
                                                                          std::string_view texture_name);

struct CpuRgbaImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba; // width*height*4 RGBA8
};
[[nodiscard]] std::optional<CpuRgbaImage> load_image_cpu_rgba(const std::filesystem::path& path);
// The same, no side longer than max_edge (0: as it is). A .dds gives one of its own smaller levels when it has it.
[[nodiscard]] std::optional<CpuRgbaImage> load_image_cpu_rgba_max(const std::filesystem::path& path, std::uint32_t max_edge);

} // namespace omsi::gfx::dx12
