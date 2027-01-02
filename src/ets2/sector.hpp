#pragma once
// A map's .mbd and its sectors (4 x 4 km each: .base, .aux and .snd hold the items and their nodes, .data the ground and the
// plants along the streets, .desc the weather). Read from version 825 or so to 907; written as 907 (game 1.59 to 1.62).

#include "ets2/common.hpp"

#include <unordered_map>

namespace omsi::ets2 {

enum ItemType : u32 {
    kTerrain = 1, kBuildings = 2, kRoad = 3, kPrefab = 4, kModel = 5, kCompany = 6, kService = 7, kCutPlane = 8, kMover = 9,
    kNoWeather = 11, kCity = 12, kHinge = 13, kAnimated = 15, kOverlay = 18, kFerry = 19, kSound = 21, kGarage = 22, kCameraPoint = 23,
    kWalker = 28, kTrigger = 34, kFuelPump = 35, kSign = 36, kBusStop = 37, kTrafficArea = 38, kBezier = 39, kCompound = 40,
    kTrajectory = 41, kMapArea = 42, kFarModel = 43, kCurve = 44, kCameraPath = 45, kCutscene = 46, kHookup = 47, kVisibility = 48, kGate = 49
};
inline constexpr u32 kVersion = 907;
inline constexpr double kSectorM = 4000.0;

struct Node {
    u64 uid = 0;
    V3 pos; // metres: x to the east, y up, z to the south
    Quat rot;
    u64 back = 0, fwd = 0;
    u32 flags = 0; // bit 0: the first node of an item, not only the end of the one before
};

// The ground of one side of a street, of a terrain or of a patch: rows away from it, columns along it
struct Grid {
    struct At {
        u16 x = 0, y = 0; // row and column of the corner
        V3 d;
    };
    std::vector<std::pair<u64, u16>> materials;
    std::vector<u32> colors, quads;
    u16 rows = 0, cols = 0;
    std::vector<At> offsets, normals;
};

struct Side {
    double size = 0; // metres of ground
    u64 profile = 0, variant = 0, look = 0, edge_r = 0, edge_l = 0, edge_look_r = 0, edge_look_l = 0;
    double coef = 1, height = 0;
    Grid grid;
};

struct Item {
    u32 type = 0;
    u64 uid = 0;
    float lo[5]{}, hi[5]{};
    u32 flags = 0;
    u8 dist = 40; // (x 10 m)
    u64 name = 0, look = 0, variant = 0; // tokens: the model, the street's look, the sign...
    std::vector<u64> nodes;
    double length = 0;
    V3 scale{1, 1, 1};
    Side side[2]; // right, left
    u32 road_flags = 0;
    u32 seed = 1;
    u64 material = 0;
    u16 origin = 0;             // prefabs: which of its nodes is nodes[0]
    std::vector<u64> parts, linked;
    u64 semaphores = 0;
    std::vector<V3> control;    // patches: 16 points from the node
    u16 tess_x = 0, tess_z = 0;
    std::vector<std::string> texts; // what a sign says
    struct Curve {
        u64 model = 0, look = 0;
        double stretch = 1, scale = 1, step = 0;
    };
    std::vector<Curve> curves;
    bool has_data = false; // its part of .data was found
};

struct Sector {
    int x = 0, z = 0;
    u32 version = kVersion;
    std::vector<Item> items;
    std::unordered_map<u64, Node> nodes;
    std::vector<std::string> problems; // for the log: what could not be read
};

struct MapHeader {
    u32 version = kVersion;
    u64 id = 0;
    V3 start;
    Quat start_rot;
    double scale = 1, city_scale = 1;
};

[[nodiscard]] std::string sector_name(int x, int z); // sec+0001-0002
[[nodiscard]] bool sector_of_name(const std::string& file, int& x, int& z);
[[nodiscard]] inline int sector_at(double m) { return static_cast<int>(std::floor(m / kSectorM)); }

[[nodiscard]] MapHeader read_mbd(const std::string& bytes);
[[nodiscard]] std::string write_mbd(const MapHeader& h);

// .base, .aux or .snd into the sector. Whatever follows an item it does not know is left out (and said in problems), the nodes
// are still found.
void read_items(Sector& s, const std::string& bytes, const std::string& what);
void read_data(Sector& s, const std::string& bytes); // after .base

[[nodiscard]] std::string write_items(const std::vector<const Item*>& items, const std::unordered_map<u64, Node>& nodes);
[[nodiscard]] std::string write_data(const std::vector<const Item*>& base_items);
[[nodiscard]] std::string write_desc();

// The way between two nodes: a cubic with the nodes' directions, as long as the item says.
struct Way {
    V3 p0, p1, t0, t1;
    Way(const Node& a, const Node& b, double len);
    [[nodiscard]] V3 at(double t) const;
    [[nodiscard]] V3 dir(double t) const; // not a unit
};
[[nodiscard]] double way_length(const V3& p0, const V3& d0, const V3& p1, const V3& d1); // of the cubic whose tangents are as long as itself

[[nodiscard]] double row_width(std::size_t i); // of the ground's rows: 1, 1, 1, 2, 6, 6, 10 ...
[[nodiscard]] int rows_for(double size);

} // namespace omsi::ets2
