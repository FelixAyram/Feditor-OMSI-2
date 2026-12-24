#pragma once
#include <cstdint>
#include <vector>

namespace omsi::gfx::dx12::texture_detail {
// RGBA pixels (tightly packed) as BC7 blocks, 16 bytes for every 4 x 4. Any thread; no graphics device needed.
[[nodiscard]] std::vector<std::uint8_t> encode_bc7(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height);
} // namespace omsi::gfx::dx12::texture_detail
