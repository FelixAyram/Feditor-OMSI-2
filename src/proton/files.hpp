#pragma once
// The files of a Proton map: .3ds meshes, .png pictures and [section] key=value texts.
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace omsi::proton {

struct V3 {
    double x = 0, y = 0, z = 0;
};
struct Uv {
    float u = 0, v = 0;
};
using Tri = std::array<std::uint32_t, 3>;

struct Mesh3 { // in the map's metres, z up; its faces are seen from where their corners run against the clock
    std::string name;
    std::vector<V3> v;
    std::vector<Uv> uv; // v upwards; empty or as many as v
    std::vector<Tri> t;
    std::vector<int> mat; // per triangle, -1 none
};
struct Mat3 {
    std::string name, texture;
    std::array<std::uint8_t, 3> rgb{200, 200, 200};
};
struct File3ds {
    std::vector<Mat3> mats;
    std::vector<Mesh3> meshes;
};
constexpr std::size_t kMost3ds = 65535; // vertices or faces of one mesh
bool write_3ds(const std::filesystem::path& p, const File3ds& f);
[[nodiscard]] bool read_3ds(const std::filesystem::path& p, File3ds& f);

bool write_png(const std::filesystem::path& p, int w, int h, int channels, const std::uint8_t* rgb); // 3: RGB, 4: RGBA

using Section = std::map<std::string, std::string>; // keys in lower case
struct Ini {
    std::vector<std::pair<std::string, Section>> s; // names in lower case, in the file's order
    [[nodiscard]] std::string get(const std::string& section, const std::string& key, const std::string& other = {}) const;
};
[[nodiscard]] Ini read_ini(const std::filesystem::path& p);
[[nodiscard]] std::string lower(std::string s);

} // namespace omsi::proton
