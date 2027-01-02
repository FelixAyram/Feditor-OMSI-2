// What the generator says, in Spanish or English (src/ui/i18n_more.cpp brings ten megabytes of other languages), and
// where its settings file would be.
#include "gen/gen.hpp"
#include "omsi/editor_map_workspace.hpp"
#include "omsi/options.hpp"
#include "omsi/sco_texture_tools.hpp"
#include "ui/i18n.hpp"

#include <algorithm>
#include <fstream>

namespace omsi::ui::i18n {
int lang_from_windows() { return static_cast<int>(Lang::En); }
const char* from_english(Lang, const char* en) { return en; }
} // namespace omsi::ui::i18n
namespace omsi::options {
std::filesystem::path editor_ui_prefs_path() { return feditor::gen::home() / "omsi_f4_editor.cfg"; }
} // namespace omsi::options
// (the PC's editor works on a copy of the map and keeps what a crash left: the phone has no such copies)
namespace omsi::map {
bool workspace_open_elsewhere(const std::filesystem::path&) { return false; }
std::optional<RecoveredEdits> pending_recovered_edits(const std::filesystem::path&) { return std::nullopt; }
std::optional<RecoveredEdits> stash_crashed_workspace(const std::filesystem::path&) { return std::nullopt; }
} // namespace omsi::map
// (src/editor/sco_texture_tools.cpp draws with Windows; of it only the picture of the shelter's glass is asked: written here without packing)
namespace omsi::sco_texture {
bool write_dds(const std::filesystem::path& file, const Picture& im, bool) {
    if (!im.ok()) return false;
    std::uint32_t h[32]{};
    std::uint32_t levels = 1;
    while ((im.w | im.h) >> levels) ++levels;
    h[0] = 0x20534444, h[1] = 124, h[2] = 0x2100F, h[3] = static_cast<std::uint32_t>(im.h), h[4] = static_cast<std::uint32_t>(im.w), h[5] = h[4] * 4, h[7] = levels;
    h[19] = 32, h[20] = 0x41, h[22] = 32, h[23] = 0xFF0000, h[24] = 0xFF00, h[25] = 0xFF, h[26] = 0xFF000000, h[27] = 0x401008;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(h), sizeof(h));
    Picture p = im;
    for (std::uint32_t l = 0; l < levels; ++l) {
        auto b = p.rgba;
        for (std::size_t i = 0; i + 3 < b.size(); i += 4) std::swap(b[i], b[i + 2]);
        o.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
        Picture half;
        half.w = std::max(1, p.w / 2), half.h = std::max(1, p.h / 2);
        half.rgba.resize(static_cast<std::size_t>(half.w) * static_cast<std::size_t>(half.h) * 4);
        const auto at = [&p](int x, int y, int c) { return static_cast<int>(p.rgba[(static_cast<std::size_t>(std::min(y, p.h - 1)) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(std::min(x, p.w - 1))) * 4 + static_cast<std::size_t>(c)]); };
        for (int y = 0; y < half.h; ++y)
            for (int x = 0; x < half.w; ++x)
                for (int c = 0; c < 4; ++c)
                    half.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(half.w) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)] =
                        static_cast<std::uint8_t>((at(x * 2, y * 2, c) + at(x * 2 + 1, y * 2, c) + at(x * 2, y * 2 + 1, c) + at(x * 2 + 1, y * 2 + 1, c)) / 4);
        p = std::move(half);
    }
    return static_cast<bool>(o);
}
} // namespace omsi::sco_texture
