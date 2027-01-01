#pragma once
// Houses with real fronts: photographs of houses, shops, factories and flats of Buenos Aires on six sheets (assets/barrio;
// their authors in AUTORES.txt, which goes with them). Ported from OpenAgus' neighbourhood look (src/zone/look, AGPL-3.0;
// see NOTICE.md), with the generator's own houses: what nobody sees left out, the roofs of the aerial's colour. Other
// places have fronts of their own: whole ones, taken apart by their storeys (city_look.hpp, assets/looks).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/city_look.hpp"

namespace omsi::routegen {

constexpr int kSheets = 6;
constexpr double kParapet = 0.45;
enum class Built : signed char { drawn = -1, house, shop, flats, shed }; // drawn: with the generator's own textures
enum class Wall : unsigned char { front, party, back };                  // looks onto the street, a neighbour, a yard

// The sheets as DXT1 with their credits in <dir>, by day and by night, unless they are there. from: a folder that has them
// already (linked instead of made again). False: this copy of the program has no pictures.
bool write_fronts(const std::filesystem::path& dir, const std::filesystem::path& from = {});
[[nodiscard]] bool has_fronts(const std::filesystem::path& dir);
// The same of a look (its place in all_looks()) and of the ones its missing pieces come from. False: some could not be made.
// source: Options::textures; from 1 on its roofs are coverings of the game's own, the nearest in colour (omsi_textures.hpp).
[[nodiscard]] bool write_look(int look, const std::filesystem::path& dir, const std::filesystem::path& from = {}, int source = 0,
                              const std::filesystem::path& omsi_root = {}, const std::function<bool()>& stop = {});
[[nodiscard]] bool front_by_storeys(int look); // its fronts are Buenos Aires' own, put together of storeys
[[nodiscard]] bool has_look(int look); // there are photographed fronts for it, its own or of those
[[nodiscard]] std::string front_night(const std::string& texture); // its picture at night ("": it has none)
[[nodiscard]] int material_of(o3d::WritableMesh& m, const std::string& texture); // the material with it, added if there is none
[[nodiscard]] const CityLook* look_of_house(const House& h); // (null: none)
// What the photographs on its street walls have: metres from the wall's first corner, as one goes round it
struct FrontOpening {
    enum Kind : signed char { door, garage, bay } kind = garage;
    std::size_t wall = 0;
    double s0 = 0, s1 = 0;
};
[[nodiscard]] std::vector<FrontOpening> openings_of(const House& h);
// The picture on its street walls, for what stands out of them: s metres along the wall, z over the house's base
[[nodiscard]] std::function<bool(int wall, double s, double z, float* uv, std::uint16_t& mat)> skin_of(o3d::WritableMesh& m, const House& h);
// Its walls (and what stands on a flat roof). p: its outline, counter-clockwise; hidden: House::hidden or empty
void add_front_walls(o3d::WritableMesh& m, const House& h, const std::vector<V2d>& p, const std::vector<float>& hidden);
// Whether a water tank of the photographs stands on its flat roof, and where
[[nodiscard]] bool roof_tank(const House& h, V2d& at);
// The photographs its street sides are from, and how far their walls are from h.tint (0: it has none)
struct Shown {
    std::vector<int> photos;
    double off = 0;
};
[[nodiscard]] Shown shown_by(const House& h);

} // namespace omsi::routegen
