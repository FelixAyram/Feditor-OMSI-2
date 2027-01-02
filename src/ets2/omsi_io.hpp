#pragma once
// OMSI's own files as the converter needs them, read and written without Feditor's map loaders (those need Windows).
// Here x is to the east, y to the north and z up, in metres of the whole map.

#include "ets2/common.hpp"

#include <filesystem>
#include <map>

namespace omsi::ets2::om {
namespace fs = std::filesystem;

inline constexpr double kTile = 300.0;
inline constexpr int kSide = 61; // heights along a tile

struct Spline {
    std::string sli; // as the map has it, with '\'
    int id = 0, prev = 0, next = 0;
    double x = 0, y = 0, z = 0;
    double heading = 0, length = 0, radius = 0; // degrees clockwise from the north; radius > 0 to the right, 0 straight
    double grad0 = 0, grad1 = 0;                // %
    bool has_dz = false;
    double dz = 0, cant0 = 0, cant1 = 0;
    bool mirror = false;
    [[nodiscard]] V3 at(double s, double side = 0) const;
    [[nodiscard]] double heading_at(double s) const; // degrees
    [[nodiscard]] double slope_at(double s) const;   // rise for each metre
};

struct Object {
    std::string sco;
    int id = 0;
    double x = 0, y = 0, z = 0, rot = 0, pitch = 0, bank = 0; // z over the ground, or of the map where the .sco says [absheight]
    std::vector<std::string> labels;
    bool absolute = true; // (while a map is made: z is of the map)
};

struct Tile {
    std::vector<Spline> splines;
    std::vector<Object> objects;
    std::vector<float> heights; // kSide x kSide from the south-west, rows to the north; empty: flat at 0
};
using Key = std::pair<int, int>;

struct Entry {
    std::string name;
    double x = 0, y = 0, z = 0, heading = 0;
};

struct Map {
    std::string name;
    std::map<Key, Tile> tiles;
    std::vector<Entry> entries;
    double tile_m = kTile;
    int next_id = 1;
    [[nodiscard]] Key key_at(double x, double y) const { return {static_cast<int>(std::floor(x / tile_m)), static_cast<int>(std::floor(y / tile_m))}; }
    [[nodiscard]] bool ground(double x, double y, double& z) const; // false where there is no tile
};

[[nodiscard]] std::vector<std::string> lines_of(const fs::path& p, bool& ok); // UTF-16, UTF-8 or Windows-1252, as UTF-8
[[nodiscard]] bool write_utf16(const fs::path& p, const std::string& utf8);
[[nodiscard]] fs::path find_file(const fs::path& root, const std::string& rel); // any case, '\' or '/'; empty if it is not there

[[nodiscard]] bool read_map(const fs::path& map_dir, Map& m, std::string& why);
// What hangs on its streets and on other things, each where it stands: z is of the map. (attached.cpp: Feditor's loaders)
[[nodiscard]] std::vector<Object> read_attached(const fs::path& omsi_root, const fs::path& map_dir, const Map& m);

// The new map's folder from the game's template, with its tiles and entry points. Throws std::runtime_error (Spanish).
void write_map(const fs::path& omsi_root, const fs::path& dir, const Map& m, const std::string& description);

struct Lane {
    double at = 0, width = 3; // to the right of the middle
    int type = 0;             // 0 vehicles, 1 people
    int dir = 0;              // 0 along, 1 against, 2 both
};
struct Profile { // a .sli
    std::vector<Lane> lanes;
    double left = 0, right = 0; // the edges of what is drawn
    bool hidden = false;
};
[[nodiscard]] bool read_sli(const fs::path& p, Profile& out);
// An asphalt street that wide with its lines, and the picture for it.
void write_street(const fs::path& sli, const Profile& p);
[[nodiscard]] bool write_bmp(const fs::path& p, int w, int h, const std::vector<u8>& rgb);


struct Sco { // an object's .sco, as far as its shape and its ways go
    struct Path {
        double x = 0, y = 0, z = 0, heading = 0, radius = 0, length = 0, grad0 = 0, grad1 = 0, width = 3;
        int type = 0, dir = 0, blinker = 0, light = -1;
        [[nodiscard]] Spline line() const;
    };
    struct Light {
        std::vector<std::pair<int, double>> phases; // 0 red, 3 red and amber, 6 green, 9 amber; seconds
    };
    std::vector<fs::path> meshes; // the .o3d files of its nearest look
    std::vector<std::string> clear; // pictures whose alpha is used, lower case
    std::vector<Path> paths;
    std::vector<Light> lights;
    double cycle = 0;
    std::string tree; // its picture: a tree OMSI draws by itself
    bool absheight = false, surface = false, editor_only = false, stop = false;
    int lamps = 0;
    bool boxed = false;      // it says how big it is
    V3 box, box_at;          // to the right, ahead and up; round where
    std::vector<fs::path> solid; // the .o3d files of its collision
};
[[nodiscard]] bool read_sco(const fs::path& p, Sco& out);

} // namespace omsi::ets2::om
