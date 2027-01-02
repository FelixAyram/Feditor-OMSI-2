// Finding and reading the game's textures without Windows (src/gfx/common/texture_files.hpp). The order of the search is
// that of src/gfx/dx12/texture/resolve.cpp: the season's folder, the .dds before the name as it is said, beside the model,
// then the game's own Texture folder. The folders are asked of the phone's file index (feditor_vfs), which is in memory.
#include "gfx/common/texture_files.hpp"

#include "omsi/path_utf8.hpp"
#include "omsi/texture_season.hpp"
#include "omsi/utf8_win32.hpp"
#include "omsi/vfs_overlay.hpp"

#include <algorithm>
#include <cstring>
#include <mutex>

#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#include "bcdec/bcdec.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_PSD
#define STBI_NO_GIF
#define STBI_MAX_DIMENSIONS 8192
#include "stb/stb_image.h"

namespace omsi::gfx::dx12 {
namespace fs = std::filesystem;
namespace {

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}
bool there(const fs::path& p) { return !p.empty() && omsi::vfs::exists(p); }

fs::path owner_dir(const fs::path& base) {
    const auto dir = base.parent_path();
    const auto ext = lower(base.extension().native());
    if (ext == ".sco" || ext == ".sli") return dir;
    for (auto p = dir; !p.empty(); p = p.parent_path()) {
        if (there(p / "texture")) return p;
        if (lower(p.filename().native()) == "model") return p.parent_path();
        if (!p.has_parent_path() || p.parent_path() == p) break;
    }
    return dir;
}
std::optional<fs::path> in_dir(const fs::path& dir, const fs::path& name) {
    auto dds = dir / name;
    dds.replace_extension(".dds");
    if (there(dds)) return dds.lexically_normal();
    if (auto as_said = dir / name; there(as_said)) return as_said.lexically_normal();
    return std::nullopt;
}
std::optional<fs::path> in_texture_folder(const fs::path& owner, const fs::path& name, bool season) {
    if (owner.empty() || name.empty()) return std::nullopt;
    if (season) {
        std::string s;
        {
            std::lock_guard lk(texture_season_mu());
            s = texture_season_state().season_dir;
        }
        for (const auto& sub : season_folder_chain(s))
            if (!sub.empty())
                if (auto hit = in_dir(owner / "texture" / sub, name)) return hit;
    }
    return in_dir(owner / "texture", name);
}
fs::path guess_root(const fs::path& from) {
    for (auto p = from; !p.empty(); p = p.parent_path()) {
        if (there(p / "texture") && there(p / "maps")) return p;
        if (p.parent_path() == p) break;
    }
    return {};
}
std::optional<fs::path> resolve(const fs::path& base, std::string_view said, const fs::path& root, bool season) {
    if (said.empty() || base.empty()) return std::nullopt;
    const std::string utf8 = is_valid_utf8(said) ? std::string(said) : acp_to_utf8(std::string(said));
    const fs::path rel = text_path(utf8);
    if (rel.is_absolute() && there(rel)) return rel.lexically_normal();
    const fs::path name = rel.filename();
    if (name.empty()) return std::nullopt;
    const auto owner = owner_dir(base);
    if (auto hit = in_texture_folder(owner, name, season)) return hit;
    if (there(owner / name)) return (owner / name).lexically_normal();
    if (auto dds = owner / name; there(dds.replace_extension(".dds"))) return dds.lexically_normal();
    if (rel.has_parent_path())
        if (auto hit = in_texture_folder(owner, rel, season)) return hit;
    return in_texture_folder(root.empty() ? guess_root(base) : root, name, season);
}

// ---- reading ----
std::uint32_t u32(const std::uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24); }

CpuRgbaImage shrink(CpuRgbaImage im, std::uint32_t max_edge) {
    while (max_edge && (std::max)(im.width, im.height) > max_edge && (im.width > 1 || im.height > 1)) {
        CpuRgbaImage h;
        h.width = (std::max)(1u, im.width / 2), h.height = (std::max)(1u, im.height / 2);
        h.rgba.resize(std::size_t{h.width} * h.height * 4);
        for (std::uint32_t y = 0; y < h.height; ++y)
            for (std::uint32_t x = 0; x < h.width; ++x) {
                const std::uint32_t x0 = (std::min)(x * 2, im.width - 1), x1 = (std::min)(x0 + 1, im.width - 1);
                const std::uint32_t y0 = (std::min)(y * 2, im.height - 1), y1 = (std::min)(y0 + 1, im.height - 1);
                const std::uint8_t* q[4] = {&im.rgba[(std::size_t{y0} * im.width + x0) * 4], &im.rgba[(std::size_t{y0} * im.width + x1) * 4],
                                            &im.rgba[(std::size_t{y1} * im.width + x0) * 4], &im.rgba[(std::size_t{y1} * im.width + x1) * 4]};
                // (colours weighed by their alpha: the black around a leaf must not darken its edge)
                const int a = q[0][3] + q[1][3] + q[2][3] + q[3][3];
                std::uint8_t* o = &h.rgba[(std::size_t{y} * h.width + x) * 4];
                for (int c = 0; c < 3; ++c)
                    o[c] = static_cast<std::uint8_t>(a ? (q[0][c] * q[0][3] + q[1][c] * q[1][3] + q[2][c] * q[2][3] + q[3][c] * q[3][3]) / a
                                                       : (q[0][c] + q[1][c] + q[2][c] + q[3][c]) / 4);
                o[3] = static_cast<std::uint8_t>(a / 4);
            }
        im = std::move(h);
    }
    return im;
}

enum class Bc { none, b1, b2, b3, b4, b5, b7 };

std::optional<CpuRgbaImage> read_dds(const std::string& f, std::uint32_t max_edge) {
    const auto* b = reinterpret_cast<const std::uint8_t*>(f.data());
    if (f.size() < 128) return std::nullopt;
    std::uint32_t h = u32(b + 12), w = u32(b + 16), mips = (std::max)(1u, u32(b + 28));
    const std::uint32_t pf = u32(b + 80), four = u32(b + 84), bits = u32(b + 88);
    const std::uint32_t mask[4] = {u32(b + 92), u32(b + 96), u32(b + 100), (pf & 1) ? u32(b + 104) : 0u};
    if (!w || !h || w > 16384 || h > 16384) return std::nullopt;
    std::size_t at = 128;
    Bc bc = Bc::none;
    const auto cc = [](const char* s) { return u32(reinterpret_cast<const std::uint8_t*>(s)); };
    if (pf & 4) {
        if (four == cc("DXT1")) bc = Bc::b1;
        else if (four == cc("DXT2") || four == cc("DXT3")) bc = Bc::b2;
        else if (four == cc("DXT4") || four == cc("DXT5")) bc = Bc::b3;
        else if (four == cc("ATI1") || four == cc("BC4U")) bc = Bc::b4;
        else if (four == cc("ATI2") || four == cc("BC5U")) bc = Bc::b5;
        else if (four == cc("DX10") && f.size() >= 148) {
            at = 148;
            switch (u32(b + 128)) {
            case 70: case 71: case 72: bc = Bc::b1; break;
            case 73: case 74: case 75: bc = Bc::b2; break;
            case 76: case 77: case 78: bc = Bc::b3; break;
            case 79: case 80: bc = Bc::b4; break;
            case 82: case 83: bc = Bc::b5; break;
            case 97: case 98: case 99: bc = Bc::b7; break;
            default: return std::nullopt;
            }
        } else return std::nullopt;
    }
    const std::uint32_t bytes_px = bits / 8;
    if (bc == Bc::none && (bytes_px < 1 || bytes_px > 4)) return std::nullopt;
    const std::size_t block = bc == Bc::b1 || bc == Bc::b4 ? 8 : 16;
    const auto level_size = [&](std::uint32_t lw, std::uint32_t lh) {
        return bc == Bc::none ? std::size_t{lw} * lh * bytes_px : std::size_t{(lw + 3) / 4} * ((lh + 3) / 4) * block;
    };
    // its own smaller level, while there is one whole in the file
    while (max_edge && mips > 1 && (std::max)(w, h) > max_edge) {
        const std::size_t next = at + level_size(w, h);
        const std::uint32_t nw = (std::max)(1u, w / 2), nh = (std::max)(1u, h / 2);
        if (next + level_size(nw, nh) > f.size()) break;
        at = next, w = nw, h = nh, --mips;
    }
    if (at + level_size(w, h) > f.size()) return std::nullopt;
    CpuRgbaImage im;
    im.width = w, im.height = h;
    im.rgba.assign(std::size_t{w} * h * 4, 255);
    const std::uint8_t* s = b + at;
    if (bc == Bc::none) {
        int shift[4]{}, len[4]{};
        for (int c = 0; c < 4; ++c)
            if (mask[c]) {
                shift[c] = __builtin_ctz(mask[c]);
                len[c] = __builtin_popcount(mask[c]);
            }
        const bool lum = !mask[1] && !mask[2] && mask[0];
        for (std::size_t i = 0; i < std::size_t{w} * h; ++i, s += bytes_px) {
            std::uint32_t v = 0;
            for (std::uint32_t k = 0; k < bytes_px; ++k) v |= static_cast<std::uint32_t>(s[k]) << (8 * k);
            for (int c = 0; c < 4; ++c)
                if (len[c]) im.rgba[i * 4 + static_cast<std::size_t>(c)] =
                        static_cast<std::uint8_t>(((v & mask[c]) >> shift[c]) * 255u / ((1ull << len[c]) - 1));
            if (lum) im.rgba[i * 4 + 1] = im.rgba[i * 4 + 2] = im.rgba[i * 4];
        }
        return im;
    }
    for (std::uint32_t y = 0; y < h; y += 4)
        for (std::uint32_t x = 0; x < w; x += 4, s += block) {
            std::uint8_t px[64];
            std::memset(px, 255, sizeof px);
            switch (bc) {
            case Bc::b1: bcdec_bc1(s, px, 16); break;
            case Bc::b2: bcdec_bc2(s, px, 16); break;
            case Bc::b3: bcdec_bc3(s, px, 16); break;
            case Bc::b7: bcdec_bc7(s, px, 16); break;
            case Bc::b4: {
                std::uint8_t r[16];
                bcdec_bc4(s, r, 4);
                for (int i = 0; i < 16; ++i) px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = r[i];
                break;
            }
            default: {
                std::uint8_t rg[32];
                bcdec_bc5(s, rg, 8);
                for (int i = 0; i < 16; ++i) px[i * 4] = rg[i * 2], px[i * 4 + 1] = rg[i * 2 + 1];
            }
            }
            for (std::uint32_t j = 0; j < 4 && y + j < h; ++j)
                std::memcpy(&im.rgba[(std::size_t{y + j} * w + x) * 4], px + j * 16, std::size_t{(std::min)(4u, w - x)} * 4);
        }
    return im;
}

} // namespace

std::optional<fs::path> resolve_texture_path(const fs::path& base, std::string_view name, const fs::path& root) {
    return resolve(base, name, root, true);
}
std::optional<fs::path> resolve_texture_path_day(const fs::path& base, std::string_view name, const fs::path& root) {
    return resolve(base, name, root, false);
}
std::optional<fs::path> resolve_object_texture(const fs::path& mesh, const fs::path& sco, std::string_view name) {
    if (auto hit = resolve_texture_path(mesh, name)) return hit;
    return sco.empty() ? std::nullopt : resolve_texture_path(sco, name);
}

std::optional<CpuRgbaImage> load_image_cpu_rgba_max(const fs::path& path, std::uint32_t max_edge) {
    std::string f;
    if (!omsi::vfs::read_file(path, f) || f.size() < 16) return std::nullopt;
    // (by its first bytes, not by its name: as the game's own loader does)
    if (f.compare(0, 4, "DDS ") == 0) {
        auto im = read_dds(f, max_edge);
        return im ? std::optional(shrink(std::move(*im), max_edge)) : std::nullopt;
    }
    int w = 0, h = 0, n = 0;
    const auto* raw = reinterpret_cast<const stbi_uc*>(f.data());
    stbi_uc* px = stbi_load_from_memory(raw, static_cast<int>(f.size()), &w, &h, &n, 4);
    if (!px) return std::nullopt;
    CpuRgbaImage im;
    im.width = static_cast<std::uint32_t>(w), im.height = static_cast<std::uint32_t>(h);
    im.rgba.assign(px, px + std::size_t{im.width} * im.height * 4);
    stbi_image_free(px);
    f.clear(), f.shrink_to_fit();
    // a picture saved with an empty alpha channel is opaque, not invisible
    bool any = false;
    for (std::size_t i = 3; i < im.rgba.size() && !any; i += 4) any = im.rgba[i] != 0;
    if (!any)
        for (std::size_t i = 3; i < im.rgba.size(); i += 4) im.rgba[i] = 255;
    return shrink(std::move(im), max_edge);
}
std::optional<CpuRgbaImage> load_image_cpu_rgba(const fs::path& path) { return load_image_cpu_rgba_max(path, 0); }

} // namespace omsi::gfx::dx12
