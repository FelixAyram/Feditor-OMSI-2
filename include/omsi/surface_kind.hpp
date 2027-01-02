#pragma once

// What a texture shows - cobbles, brick, asphalt, a sign, a tree - and with that whether it may have depth, how much of
// it, and what a tyre sounds like on it. Three witnesses, heard together: the file's name in the languages maps are made
// in, the folder and material it is used by, and the picture itself. Standard C++ only; a worker asks once per texture.

#include <cstdint>
#include <string_view>

namespace omsi::surface {

enum class Kind : std::uint8_t {
    Unknown, Asphalt, Concrete, Slabs, Cobbles, Brick, RoofTiles, Gravel, Earth, Grass, Sand, Snow, Wood, Metal, Grate, Kerb, Plaster, Stone, Tiles,
    // never any depth, whatever the picture looks like:
    Glass, Sign, Marking, Foliage, People, Vehicle,
    Count
};
const char* name_of(Kind k);

// What a picture looks like. All shares and strengths are 0..1.
struct Look {
    bool valid = false;
    float light = 0.f;    // mean luminance
    float contrast = 0.f; // standard deviation of it
    float grain = 0.f;    // what changes from one texel to its neighbours
    float red = 0.f, green = 0.f; // how much it leans to brick red / to leaves (below zero: away from them)
    float flat = 0.f;     // share of texels that are just like their neighbours: drawn, not photographed
    float ink = 0.f;      // share of hard edges between two flat colours: letters, symbols
    float holes = 0.f;    // share cut out by a hard alpha
    float rows = 0.f, cols = 0.f; // how regularly dark lines come back, lying / upright
    float net = 0.f;      // dark lines all over, in no courses: cobbles, crazy paving
};
Look look_at(const std::uint8_t* rgba, int width, int height);

struct Use {
    bool windows = false; // windows shine in its night picture: the wall of a house
    bool cutout = false;  // its material cuts holes by alpha
};

struct Verdict {
    Kind kind = Kind::Unknown;
    float sure = 0.f;        // 0..1
    bool relief = true;      // may have depth
    bool joints = true;      // its lines are gaps (else they are colour: cracks, tar, paint)
    float joint = 0.f;       // metres its gaps go down; 0 with `joints`: as the picture suggests
    float uneven = 0.f;      // metres between one stone and the next
    float grain = 0.f;       // metres between its light and its dark places (gravel, earth)
    float step = 0.f;        // metres each course lies over the next (roof tiles)
    float deepest = 0.f;     // metres at most, for height maps that came with the texture (0: not known)
};
// `path`: UTF-8, with its folders. `look` may be null (not read).
Verdict classify(std::string_view path, const Look* look = nullptr, Use use = {});

// What a tyre rolls on: OMSI's [surface] 0 asphalt 1 concrete 2 cobbles 3 dirt 4 grass 5 gravel 6 snow, and our own
// 8 metal 9 wood 10 paving slabs 11 grate or manhole; -1: nothing to go by.
int tyre_surface(const Verdict& v);

} // namespace omsi::surface
