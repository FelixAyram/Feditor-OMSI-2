#pragma once
// Places people know: a great railway terminal, a town's small station, a bus station, Blackpool's tower and arch. Built of the
// parts in assets/places (made by tools/places with Blender; no file of anybody else), each to the outline and height it has.
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::places {

struct P3 {
    double x = 0, y = 0, z = 0;
};
constexpr int kLevels = 3; // near, middle, far

// A model in its three levels. x east, y north, z up, metres
struct Model {
    o3d::WritableMesh m[kLevels];
    // a part of the kit: its front (+y) turned to `out`, stretched by `by`
    void add(const char* part, P3 at, V2d out = {0, 1}, P3 by = {1, 1, 1});
    // a flat face, seen from where it turns against the clock, in tiles of `every` metres of the picture's square `tile`
    void face(P3 a, P3 b, P3 c, P3 d, int tile, double every, int last_level = kLevels - 1);
};

struct Site {
    std::vector<V2d> ring;               // its outline, metres from the model's middle
    double high = 0;                     // as mapped (0: not known)
    std::function<bool(V2d, double)> rail; // is a track nearer than that?
    std::function<double(V2d)> street;   // how far a street is
};
[[nodiscard]] double area_of(const std::vector<V2d>& ring);
// False: the outline is none for it, and the building stays as any other.
bool terminal(Model& m, const Site& s);     // walls all along the outline, a front with its arch, a glazed hall behind
bool town_station(Model& m, const Site& s); // two storeys, hipped roof, an awning over the platform
[[nodiscard]] bool is_bus_hall(const Tags& t); // a bus station's own building, low enough for streets to go under a roof there
bool bus_roof(Model& m, const Site& s);     // a roof on columns, streets under it; street(): no column nearer than 0.6 m

[[nodiscard]] bool ready(); // is the kit there?
// <dir>\<stem>.sco, its models and pictures. solid: a bus runs into it
bool write(const std::filesystem::path& dir, const std::string& stem, Model&& m, bool solid);

} // namespace omsi::routegen::places
