#pragma once
// Pictures of OMSI's objects read without Windows: .bmp, .tga, .dds (DXT1, 3, 5 and plain), .png and .jpg (not progressive).

#include "ets2/common.hpp"

namespace omsi::ets2 {

struct Image {
    int w = 0, h = 0;
    std::vector<u8> rgba; // rows from the top
};
[[nodiscard]] bool read_image(const std::string& bytes, Image& out); // told by what it holds, not by its name
// To sides that are powers of two and no longer than most, as the game's tools ask.
[[nodiscard]] Image fit_image(const Image& in, int most = 1024);
[[nodiscard]] std::string write_tga(const Image& in, bool alpha);

} // namespace omsi::ets2
