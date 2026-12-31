#pragma once
// Reads lossless WebP pictures (VP8L, https://developers.google.com/speed/webp/docs/webp_lossless_bitstream_specification):
// Windows only reads them where somebody installed its extension.
#include <cstdint>
#include <vector>

namespace omsi::routegen {

// ARGB, row by row. False: broken, or not a lossless one.
[[nodiscard]] bool read_webp_lossless(const std::uint8_t* data, std::size_t size, int& w, int& h, std::vector<std::uint32_t>& argb);

} // namespace omsi::routegen
