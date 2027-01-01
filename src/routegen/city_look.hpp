#pragma once
// What a place looks like: its houses' fronts and shapes, its streets and pavements. A look is a folder of pictures
// (assets/looks/<id>) and a few numbers; the generator takes the one of the place the map is of, or the nearest in kind.
#include <filesystem>
#include <string>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen {

struct CityLook {
    std::string id;       // "ba_palermo", "ba_solano", "london", "paris", "ireland", "poland", "italy"...
    std::string name;     // as the user reads it
    std::string fallback; // the look its missing pieces are taken from ("" the generator's own drawn ones)
    // shapes: how likely each is, 0..1 (house_shapes.cpp)
    float pitched = 0.5f;    // a roof with a ridge (else flat with a parapet)
    float slope = 35.f;      // its pitch, degrees
    float mansard = 0.f;     // Paris: a steep zinc or slate storey with dormers
    float bay = 0.f;         // London: a bay window, one or two storeys
    float chimneys = 0.f;    // at the party walls
    float setback = 0.f;     // houses with a front garden or yard before them, metres
    float railing = 0.f;     // a front fence: iron railings (rejas) on a low wall
    float garage = 0.f;      // a garage door in the front, with its slope over the kerb
    float balcony = 0.f;
    float plot = 8.66f;      // the usual width of a front, metres
    int storeys_lo = 1, storeys_hi = 2; // of a plain house
    // streets (street_look.cpp): names of its tiles in assets/looks/<id>, "" the generator's own
    std::string road, side, kerb, cobble;
    bool centre_yellow = false; // the line between the two ways
    bool row = false;           // its houses stand wall to wall on the sidewalk's edge: the outlines are brought there
    // (the rest: world_looks.inc.cpp)
    float ac = 0;               // how many of its flats' windows have an air conditioner under them, 0..1
    char tank = 0;              // what holds the water on its flat roofs: 0 nothing, 'r' a round drum, 'c' a box of concrete
    float eave = 0;             // how far its roofs stand out over the walls, m (0: a hand's breadth or two)
    float wood = 0;             // houses with a wooden upper storey and a balcony before it, under a wide roof (the Alps)
    int flats_lo = 4, flats_hi = 8; // storeys of a block of flats nobody has counted
    int low_m2 = 0;             // an outline of fewer m2 is a low house, whatever storeys_lo says (0: the look has no rule by size)
    std::vector<Rgb> walls;     // its walls' usual colours: the photographs nearest to them are taken
    std::string loans;          // the fronts others lend it, "look:photo,photo;look:..."
};

// The look for a place: by town where there is one, else by country, else by what is nearest in kind. cc: "AR" ("": as
// the place says).
[[nodiscard]] const CityLook& look_of(const std::string& cc, double lat, double lon);
// up: the height of its ground, m: in the Alps a village has a look of its own (NaN: not known)
[[nodiscard]] const CityLook& look_of(const std::string& cc, double lat, double lon, double up);
// The country, as far as the nearest of some 500 places says it (no network): "AR"
[[nodiscard]] std::string country_near(double lat, double lon);
[[nodiscard]] const std::vector<CityLook>& all_looks();
[[nodiscard]] int look_index(const std::string& id); // in all_looks(), -1: there is none
[[nodiscard]] std::filesystem::path look_dir(const CityLook& l); // assets/looks/<id> of this copy of the program ("" none)
[[nodiscard]] std::filesystem::path pictures_dir(const CityLook& l); // the same, of one without a folder its first lender's

// A front of a look, as its fronts.csv says (one line each: sheet,x,y,w,h,kind,width_m,height_m,storeys,garage_x0,garage_x1
// and, if they are known, text,photo,r,g,b,door_x0,door_x1,bay_x0,bay_x1; '#' a comment): the place on the sheet in pixels, the real size, where its garage
// door is (metres from its left, -1 none).
//   sheet: 0 hoja_a.jpg, 1 hoja_b.jpg...; of a roof its own picture instead, 0 techo_a.jpg, 1 techo_b.jpg...
//   house, shop, flats, shed: a whole front from the ground to its top, all its storeys about as high: the generator takes
//     them apart to build a lower or a higher house of it
//   party: a bare wall, repeated over the walls towards the neighbours (a piece of the sheet, best 4 x 3.2 m)
//   roof: a covering that repeats seamlessly to all sides; x and y 0, w and h the whole picture
struct LookFront {
    int sheet = 0, x = 0, y = 0, w = 0, h = 0;
    enum Kind : signed char { house, shop, flats, shed, party, roof } kind = house;
    float width_m = 8.f, height_m = 6.f;
    int storeys = 2;
    float garage_x0 = -1.f, garage_x1 = -1.f;
    bool text = false;        // it has writing on it: never shown mirrored
    int photo = -1;           // which photograph it is of: the same one is not put twice side by side (-1: its own)
    int r = -1, g = -1, b = -1; // its wall's colour
    float door_x0 = -1.f, door_x1 = -1.f, bay_x0 = -1.f, bay_x1 = -1.f; // as the garage door: the door, a bay window
    int from = -1;            // the look that lends it, in all_looks(): the sheet is one of that one's (-1: its own)
};
[[nodiscard]] const std::vector<LookFront>& fronts_of(const CityLook& l);
// Its pictures as a map has them, in Sceneryobjects\feditor_<map>\texture: "asp_<id>_hoja_a.dds" of hoja_a.jpg.
[[nodiscard]] std::string look_texture(const CityLook& l, const std::string& stem);

} // namespace omsi::routegen
