#include "engine/words.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "third_party/stb_truetype.h"

namespace feditor {
namespace osco = omsi::sco;
namespace {
struct Letters {
    std::vector<unsigned char> file;
    stbtt_fontinfo font{};
    bool ok = false;
    Letters() {
        for (const char* f : {"/system/fonts/Roboto-Bold.ttf", "/system/fonts/Roboto-Regular.ttf", "/system/fonts/DroidSans-Bold.ttf", "/system/fonts/DroidSans.ttf", "/system/fonts/NotoSans-Regular.ttf",
                              "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"}) {
            std::ifstream in(f, std::ios::binary);
            file.assign(std::istreambuf_iterator<char>(in), {});
            if (!file.empty() && (ok = stbtt_InitFont(&font, file.data(), std::max(0, stbtt_GetFontOffsetForIndex(file.data(), 0))) != 0)) return;
        }
    }
};
std::vector<std::vector<int>> letters_of(const std::string& s) {
    std::vector<std::vector<int>> lines(1);
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i++]);
        int v = c;
        const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) v = c & (0x3F >> more);
        for (int k = 0; k < more && i < s.size(); ++k) v = v << 6 | (static_cast<unsigned char>(s[i++]) & 0x3F);
        if (v == '\n') lines.emplace_back();
        else if (v >= 32) lines.back().push_back(v);
    }
    return lines;
}
} // namespace

std::optional<osco::TextTextureImage> draw_words(const osco::ScoTextTexture& how, const std::string& text, const std::filesystem::path& omsi) {
    auto im = osco::rasterize_text_texture(how, text, omsi);
    if (!im) return im;
    bool any = false;
    for (std::size_t i = 3; i < im->rgba.size() && !any; i += 4) any = im->rgba[i] != 0;
    static const Letters l;
    const auto lines = letters_of(text);
    if (any || !l.ok || std::all_of(lines.begin(), lines.end(), [](const auto& v) { return std::all_of(v.begin(), v.end(), [](int c) { return c == ' '; }); })) return im;
    const int w = static_cast<int>(im->width), h = static_cast<int>(im->height);
    int up = 0, down = 0, gap = 0;
    stbtt_GetFontVMetrics(&l.font, &up, &down, &gap);
    const auto wide = [&](const std::vector<int>& v) {
        int n = 0;
        for (const int c : v) {
            int a = 0, b = 0;
            stbtt_GetCodepointHMetrics(&l.font, c, &a, &b);
            n += a;
        }
        return static_cast<float>(n);
    };
    // as big as it fits
    float k = static_cast<float>(h) * 0.92f / (static_cast<float>(up - down) * static_cast<float>(lines.size()));
    for (const auto& v : lines)
        if (const float n = wide(v); n > 0) k = std::min(k, static_cast<float>(w) * 0.96f / n);
    const float row = static_cast<float>(up - down) * k;
    float y = (static_cast<float>(h) - row * static_cast<float>(lines.size())) * 0.5f + static_cast<float>(up) * k;
    const int rgb[3] = {how.color_mode ? 255 : how.r, how.color_mode ? 255 : how.g, how.color_mode ? 255 : how.b};
    for (const auto& v : lines) {
        float x = how.align == 0 ? 0.f : (static_cast<float>(w) - wide(v) * k) * (how.align == 2 ? 1.f : 0.5f);
        for (const int c : v) {
            int gw = 0, gh = 0, dx = 0, dy = 0, a = 0, b = 0;
            auto* g = stbtt_GetCodepointBitmap(&l.font, k, k, c, &gw, &gh, &dx, &dy);
            for (int j = 0; j < gh; ++j)
                for (int i = 0; i < gw; ++i) {
                    const int px = static_cast<int>(x) + dx + i, py = static_cast<int>(y) + dy + j;
                    if (px < 0 || py < 0 || px >= w || py >= h || !g[j * gw + i]) continue;
                    auto* p = &im->rgba[(static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px)) * 4];
                    for (int q = 0; q < 3; ++q) p[q] = static_cast<std::uint8_t>(std::clamp(rgb[q], 0, 255));
                    p[3] = std::max(p[3], g[j * gw + i]);
                }
            stbtt_FreeBitmap(g, nullptr);
            stbtt_GetCodepointHMetrics(&l.font, c, &a, &b);
            x += static_cast<float>(a) * k;
        }
        y += row;
    }
    return im;
}
} // namespace feditor
