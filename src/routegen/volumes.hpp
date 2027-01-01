#pragma once
// Draws the pieces massing.hpp makes of a building into its cell's mesh: smooth shafts, balls and masts in the colour the
// map says, a base of glass between piers, churches with their tall windows, belfries and spires, and the roofs that
// add_house() has not got (pyramid, dome, onion, cone, barrel, one slope, gable of a told height). And the building a
// railway goes through: its opening framed, high in the base, the towers standing back on a planted roof.
#include <filesystem>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/massing.hpp"

namespace omsi::routegen {

constexpr const char* kPlainTexture = "f4_casa_liso.dds";       // a thousand plain colours
constexpr const char* kGlassTexture = "f4_ventanal.dds";   // the base's: glass between piers (and its twin at night)
[[nodiscard]] std::string church_texture(int wall);        // f4_iglesia_1.dds...
[[nodiscard]] int nearest_church(Rgb wall);                // the ChurchWall for a colour
bool write_volume_textures(const std::filesystem::path& dir); // unless they are there
[[nodiscard]] int nearest_facade(Rgb wall); // of add_house()'s drawn fronts

// Any House; one with piece 0 and a flat top is add_house()'s as ever. h.base: the cell's height, as there.
void add_volume(o3d::WritableMesh& m, const House& h);
// The roof of a base its towers stand on: a parapet, lawn and shrubs between them (nothing where they are)
void add_roof_garden(o3d::WritableMesh& m, const std::vector<V2d>& ring, double z, const std::vector<House>& on, unsigned seed, bool planted = true);

// A building something runs through: along d by o, lo to hi across it (right of d), from floor to ceil.
struct Opening {
    V2d o, d;
    double lo = 0, hi = 0, floor = 0, ceil = 0;
};
struct Pierced {
    double base = 0;    // its lowest storey's height
    int base_floors = 0; // up to the top of the opening (0: as it comes out)
    int above = 0;      // storeys over it
    MassUse use = MassUse::home;
    bool planted = true; // its roof
};
void add_pierced_house(o3d::WritableMesh& m, const House& h, const Opening& w, const Pierced& q);

} // namespace omsi::routegen
