#pragma once
// What sco_texture_tools.cpp and sco_texture_bake.cpp share.
#include "omsi/sco_texture_tools.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::sco_texture::detail {

[[nodiscard]] std::string lower(std::string_view s);
[[nodiscard]] std::string trimmed(std::string_view s);
[[nodiscard]] std::string file_part(std::string_view name); // after the last slash
[[nodiscard]] std::filesystem::path path_of(const std::string& bytes); // of the PC's page
[[nodiscard]] std::string bytes_of(const std::filesystem::path& p);    // the other way round
[[nodiscard]] std::filesystem::path key_of(const std::filesystem::path& p); // the same for the same file however it is written
[[nodiscard]] bool is_tag(std::string_view line);
// The picture beside it for a season or the night ("Winter", "night"...); empty: none.
[[nodiscard]] std::filesystem::path beside(const std::filesystem::path& texture, const char* folder);
[[nodiscard]] bool write_o3d(const std::filesystem::path& file, const std::vector<o3d::Vertex>& v, const std::vector<o3d::TriangleU32>& t,
                             const std::vector<o3d::Material>& mats, const o3d::TransformBlock* axes);
[[nodiscard]] std::vector<std::string> read_lines(const std::filesystem::path& file);
[[nodiscard]] bool write_lines(const std::filesystem::path& file, const std::vector<std::string>& lines);
// A free folder <folder>\<name> (or <name>_2...), and the one it is made in until it is whole.
struct Room {
    std::filesystem::path last, part;
    [[nodiscard]] bool open(const std::filesystem::path& folder, const std::string& name);
    [[nodiscard]] bool close(); // it gets its name
    ~Room();                    // (not closed: thrown away)
private:
    bool open_ = false;
};

inline constexpr const char* kSeasons[] = {"Spring", "Summer", "SummerDry", "Fall", "Winter", "WinterSnow", "WinterSnowfall"};

// Brings along to a new folder the files a .sco and its texts name.
class Carrier {
public:
    Carrier(std::filesystem::path to, std::filesystem::path omsi) : to_(std::move(to)), omsi_(std::move(omsi)) {}
    struct Line {
        std::string text;
        bool ready = false; // written by us: nothing to look for in it
    };
    // The lines with the names their files have in the copy. from: the text they are out of; base: its object's folder.
    [[nodiscard]] std::vector<std::string> carry(const std::vector<Line>& lines, const std::filesystem::path& from, const std::filesystem::path& base);
    // A texture and its night, seasons and maps. What to call it where it was called `said`; nullopt: it could not be copied.
    [[nodiscard]] std::optional<std::string> texture(const std::filesystem::path& file, const std::string& said);
    // Any other file; its place in the copy (empty: it could not be copied).
    [[nodiscard]] std::filesystem::path file(const std::filesystem::path& src, const std::filesystem::path& base);
    // A name nobody has in <copy>\<sub>: `want` or want_2... (with its extension)
    [[nodiscard]] std::string free_name(const std::string& sub, const std::string& want);
    // That texture is already there under that name (written by us).
    void have_texture(const std::filesystem::path& file, const std::string& stem) { textures_[key_of(file)] = stem; }
    void count(const std::filesystem::path& written);

    int files = 0;
    std::uint64_t bytes = 0;
    bool failed = false;

private:
    [[nodiscard]] bool copy(const std::filesystem::path& a, const std::filesystem::path& b);
    std::filesystem::path to_, omsi_;
    std::map<std::filesystem::path, std::string> textures_;           // the file, its stem in the copy
    std::map<std::filesystem::path, std::filesystem::path> files_;    // the file, its place in the copy
    std::set<std::string> taken_;                                     // sub\name, lower case (a texture: without extension)
};

} // namespace omsi::sco_texture::detail
