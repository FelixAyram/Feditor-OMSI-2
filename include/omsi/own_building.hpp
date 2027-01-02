#pragma once
// A house or a building of one's own from its measures, and details to put on another object: volumes with their floors,
// roof, windows and doors, each front with its own paint. Everything is made here - the mesh, and the textures painted from
// a material and a colour - and written in a new folder: no texture is taken from a photo, from a map's picture nor from
// another object. Needs neither Windows nor a map: src/test/own_building_test.cpp.
//   x to the right, y to the back, z up, metres; the front looks to -y (south when it is not turned).
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "beamng/bng_json.hpp"
#include "omsi/o3d_writer.hpp"

namespace omsi::own_building {

using Rgb = std::array<std::uint8_t, 3>;
enum class Stuff { plaster, brick, stone, wood, concrete, tiles, metal, glass, roof_tiles, slate, gravel, grass };
struct Paint {
    Stuff stuff = Stuff::plaster;
    Rgb color{214, 204, 186};
    bool operator==(const Paint&) const = default;
};

struct Windows {
    int each_floor = -1; // how many side by side (-1: as many as look right; 0: none)
    float w = 1.2f, h = 1.4f, sill = 0.9f;
    bool ground = true;  // on the ground floor too
    bool shutters = false;
    Rgb frame{240, 240, 236}, glass{74, 92, 104};
    bool operator==(const Windows&) const = default;
};
struct Door {
    float at = 0.5f; // along the front, from its left (0..1)
    float w = 1.f, h = 2.1f;
    Rgb color{92, 62, 42};
    bool glass = false; // a shop's
    bool operator==(const Door&) const = default;
};
struct Front {
    Paint wall;
    Windows win;
    std::vector<Door> doors;
    bool shop = false; // the ground floor is a shop window
    Paint base{Stuff::stone, {132, 128, 120}}; // a plinth of this, as high as...
    float base_h = 0.f;
    bool operator==(const Front&) const = default;
};
struct Roof {
    enum class Kind { flat, gable, hip, shed } kind = Kind::gable;
    float pitch = 30.f; // degrees
    float eaves = 0.4f; // how far it comes out
    float parapet = 0.5f; // (flat)
    Paint paint{Stuff::roof_tiles, {150, 74, 52}};
    bool along_x = true; // its ridge; a shed: it goes up to the back (else: to the right)
};
struct Volume {
    float x = 0.f, y = 0.f; // its middle
    float w = 9.f, d = 8.f;
    float base = 0.f; // over the ground
    int floors = 1;
    float floor_h = 2.8f, ground_h = 2.8f;
    Roof roof;
    std::array<Front, 4> fronts; // front (-y), right (+x), back (+y), left (-x)
    [[nodiscard]] float height() const { return ground_h + floor_h * static_cast<float>(floors - 1); }
};
struct Detail { // a piece: its bottom's middle, which way it is turned (degrees clockwise) and its size
    enum class Kind { box, cylinder, wedge, awning, balcony, steps, railing, window, door } kind = Kind::box;
    float x = 0.f, y = 0.f, z = 0.f, turn = 0.f, w = 1.f, d = 1.f, h = 1.f;
    Paint paint;
};
struct Building {
    std::string name;             // as it is shown
    std::vector<Volume> volumes;  // (none: only details)
    std::vector<Detail> details;
};

// What was asked for ("": fine; else what is wrong with it, for the AI to read). Measures are checked: nothing is made of
// more than kMostTriangles nor of more than kMostTextures.
inline constexpr std::size_t kMostTriangles = 60000, kMostTextures = 24;
[[nodiscard]] std::string read_building(const bng::JsonValue& a, Building& b);
[[nodiscard]] std::string read_details(const bng::JsonValue& a, Building& b);
[[nodiscard]] std::optional<Rgb> read_color(const std::string& s); // "#c8b49a"

struct Image {
    int w = 0, h = 0;
    std::vector<std::uint8_t> bgr; // top row first
};
struct Texture {
    std::string file;
    Image day, night; // (night: what shines; empty: nothing)
};
struct Made {
    o3d::WritableMesh mesh, walls; // walls: what a bus runs into (may be empty)
    std::vector<Texture> textures; // as many as materials, in their order
    float high = 0.f;              // metres
};
[[nodiscard]] std::string make(const Building& b, Made& m); // "": made

[[nodiscard]] std::string folder_name(const std::string& name); // letters, digits and _, never a name Windows keeps for itself
// Writes dir/<stem>.sco, model/ and texture/. dir must not exist: nothing of anybody is written over. "": done.
[[nodiscard]] std::string write(const std::filesystem::path& dir, const std::string& stem, const Made& m);
[[nodiscard]] bool write_bmp(const std::filesystem::path& p, const Image& i);

} // namespace omsi::own_building
