// A house one can go into, made to the measure of one of the map's (Feditor 1.49, the story's homes): its rooms, its walls
// with doors and windows, its roof, and the furniture with room to walk between it. Only std; no globals, and no files but
// for save(): whoever calls it puts it where the map's house was, and only while one plays (neither the .sco nor the map is
// written). The same Spec gives the same house.
//   Metres, z up; 0, 0, 0 is the middle of the house on the floor inside, and its entrance is towards +y. The ground is
//   House::ground. Degrees of yaw go to the left (from x to y). A piece at yaw 0 faces -y.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace omsi::house {

struct Spec {
    float w = 10.f, d = 9.f, h = 6.f; // of the map's house: across its front, in depth, in height
    std::uint32_t seed = 1;           // which of the many
    int tier = 0;                     // 0 plain, 1 with a yard, 2 chalet, 3 large (as story_home_name)
};

// Whether a house of that measure can be made into one: not a shed, not a block of flats
bool fits(float w, float d, float h);

struct Piece { // of the furniture: a line of muebles.txt (tools/house)
    std::string kind, model; // model: <model>.sco
    float w = 0.f, d = 0.f, h = 0.f;
    unsigned tiers = 0;      // bit n: for houses of tier n
};
std::vector<Piece> read_pieces(const std::string& text);

enum class Surface { Floor, Wall, Ceiling, Outside, Roof, Frame, Glass, Stone, Metal };

struct Vertex {
    float x = 0.f, y = 0.f, z = 0.f, nx = 0.f, ny = 0.f, nz = 0.f, u = 0.f, v = 0.f;
};

struct Mesh { // one for each surface of each room: to paint the walls of one is to change its tint
    Surface surface = Surface::Wall;
    int room = -1;         // -1: outside
    std::string texture;   // without path: casa_*.dds
    std::uint32_t tint = 0xFFFFFF; // times the texture
    std::vector<Vertex> v;
    std::vector<std::uint32_t> idx; // counter-clockwise seen from where it is looked at
};

struct Room {
    enum Kind { Living, Kitchen, Bedroom, Bathroom } kind = Living;
    float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
};

struct Door {
    float x = 0.f, y = 0.f, z = 0.f; // its hinge, on the floor
    float closed = 0.f, open = 90.f; // where the leaf goes from the hinge
    float w = 0.85f, h = 2.05f;
    int from = 0, to = -1;           // rooms; -1: outside (the entrance: the first)
    Mesh leaf;                       // from the hinge along +x
};

enum class Use { None, Sit, Sleep, Watch, Cook, Food, Dishes, Wash, Shower, Toilet, Laundry, Clothes };

struct Item {
    std::string kind, model; // model empty: its mesh is among the house's (the shower)
    float x = 0.f, y = 0.f, z = 0.f, yaw = 0.f, scale = 1.f;
    float w = 0.f, d = 0.f, h = 0.f;
    int room = 0;
    Use use = Use::None;
    float at[2] = {};        // where one stands to use it
};

struct Solid { // what stops who walks: a box turned about z
    float x = 0.f, y = 0.f, hw = 0.f, hd = 0.f; // its middle; half of it along its own x and y
    float yaw = 0.f, z0 = 0.f, z1 = 0.f;
};

struct Ground { // what one walks on
    float x = 0.f, y = 0.f, hw = 0.f, hd = 0.f, yaw = 0.f, z = 0.f;
};

struct House {
    bool ok = false;
    float ground = 0.f;  // the street's height against the floor inside
    float ceiling = 0.f;
    float entrance[3] = {}, entrance_yaw = 0.f; // outside, before the door; the way it is from there
    std::vector<Room> rooms;
    std::vector<Mesh> meshes;
    std::vector<Door> doors;
    std::vector<Item> items;
    std::vector<Solid> solids; // walls and furniture; not the leaves of the doors
    std::vector<Ground> grounds;
};

House make(const Spec& s, const std::vector<Piece>& pieces);

// As objects of the map: <folder>/<name>.sco and, for each door, <folder>/<name>_p<n>.sco (its hinge at 0, 0, 0), with their
// .o3d. What has a tint gets a texture of its own in that colour, made from the one in `textures` (ours: DXT1); the others
// are copied. paint: another colour for the walls of a room, 0xRRGGBB (empty, or -1: as they came). false: not written.
bool save(const House& h, const std::filesystem::path& folder, const std::string& name, const std::filesystem::path& textures,
          const std::vector<std::int64_t>& paint = {});

} // namespace omsi::house
