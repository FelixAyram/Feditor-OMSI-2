#pragma once
// Houses with real fronts: photographs of houses, shops, factories and flats of Buenos Aires on six sheets (assets/barrio;
// their authors in AUTORES.txt, which goes with them). Ported from OpenAgus' neighbourhood look (src/zone/look, AGPL-3.0;
// see NOTICE.md), with the generator's own houses: what nobody sees left out, the roofs of the aerial's colour.
#include <filesystem>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen {

constexpr int kSheets = 6;
constexpr double kParapet = 0.45;
enum class Built : signed char { drawn = -1, house, shop, flats, shed }; // drawn: with the generator's own textures
enum class Wall : unsigned char { front, party, back };                  // looks onto the street, a neighbour, a yard

// The sheets as DXT1 with their credits in <dir>, by day and by night, unless they are there. from: a folder that has them
// already (linked instead of made again). False: this copy of the program has no pictures.
bool write_fronts(const std::filesystem::path& dir, const std::filesystem::path& from = {});
[[nodiscard]] bool has_fronts(const std::filesystem::path& dir);
void front_materials(o3d::WritableMesh& m); // appended after house_materials()'s
// Its walls (and what stands on a flat roof). p: its outline, counter-clockwise; hidden: House::hidden or empty
void add_front_walls(o3d::WritableMesh& m, const House& h, const std::vector<V2d>& p, const std::vector<float>& hidden);
// The photographs its street sides are from, and how far their walls are from h.tint (0: it has none)
struct Shown {
    std::vector<int> photos;
    double off = 0;
};
[[nodiscard]] Shown shown_by(const House& h);

} // namespace omsi::routegen
