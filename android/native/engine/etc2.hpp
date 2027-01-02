#pragma once
// A small, quick ETC2 writer (the compressed format every OpenGL ES 3 phone reads): the textures of the map take 1/8 of the
// memory (1/4 with transparency). Made from the format's public description for Feditor.
#include <cstdint>
#include <vector>

namespace feditor {
// w, h: any; the edge blocks repeat the last row and column. alpha: RGBA8 (16 bytes a block), else RGB8 (8 bytes).
std::vector<std::uint8_t> encode_etc2(const std::uint8_t* rgba, int w, int h, bool alpha);
inline std::size_t etc2_size(int w, int h, bool alpha) { return static_cast<std::size_t>((w + 3) / 4) * static_cast<std::size_t>((h + 3) / 4) * (alpha ? 16u : 8u); }
// For the tests: one block back to pixels (4x4 RGBA), only the modes the writer uses.
void decode_etc2_block(const std::uint8_t* block, bool alpha, std::uint8_t out[64]);
} // namespace feditor
