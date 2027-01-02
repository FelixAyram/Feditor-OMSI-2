#pragma once
// Where the "Asistente" puts things: what part of the ground the streets take, what can be seen from a spot without
// crossing one (its block), houses side by side with their fronts to a street, things scattered over a block. Only
// geometry: the map is not touched.
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "omsi/map_types.hpp"
#include "omsi/sco_types.hpp"

namespace omsi::assistant {

struct Way { // a strip of ground with traffic, as it is laid: > 0 to its right
    enum class Kind { street, crossing, rail, foot } kind = Kind::street; // crossing: one of the ways through it
    map::SplineInst s;
    float l = 0.f, r = 0.f;   // its kerbs
    float el = 0.f, er = 0.f; // its outer edges, with the sidewalks
    std::vector<std::array<float, 2>> line; // its middle, a point every few metres
};
[[nodiscard]] std::optional<Way> way_of(const map::SplineInst& s); // none: nobody goes along it (a fence, a river...)
// The cars' ways of an object (a crossing, a hump): they fill the gaps between the streets.
[[nodiscard]] std::vector<Way> ways_through(const sco::SceneryObject& o, float x, float y, float yaw_deg);

struct Standing { // what is there already, or will be: nothing else within its reach
    float x = 0.f, y = 0.f, r = 0.f;
};

// Is a point on one of them, or `margin` m from it? outer: with its sidewalks, and footpaths count too.
[[nodiscard]] bool on_way(const std::vector<Way>& ways, float x, float y, float margin, bool outer);
// Can b be reached from a without crossing a street?
[[nodiscard]] bool same_block(const std::vector<Way>& ways, float ax, float ay, float bx, float by);
[[nodiscard]] bool taken(const std::vector<Standing>& all, float x, float y, float r);

// A building's plan in its own frame, from its model. front: the side with the door, 0 +x, 1 +y, 2 -x, 3 -y.
struct Body {
    std::filesystem::path sco;
    int front = 0;
    float x0 = 0.f, x1 = 0.f, y0 = 0.f, y1 = 0.f;
};
[[nodiscard]] std::optional<Body> body_of(const std::filesystem::path& sco, const std::filesystem::path& omsi_root, int front);
// The heading an object needs so that its front looks that way (both in degrees, clockwise from north).
[[nodiscard]] float facing(float towards_deg, int front);

struct Put {
    float x = 0.f, y = 0.f, yaw = 0.f;
    std::size_t what = 0; // of the bodies
};
struct Block { // only what is in the block of a spot, no farther than that
    float x = 0.f, y = 0.f, reach = 0.f;
};
// Side by side along those streets, {which of `ways`, side: -1 left, 1 right}.
[[nodiscard]] std::vector<Put> houses(const std::vector<Way>& ways, const std::vector<std::pair<std::size_t, int>>& fronts, const std::vector<Body>& bodies,
                                      const std::vector<Standing>& there, const std::optional<Block>& in, int most, std::uint32_t seed);
// Here and there over a block, about `step` m apart.
[[nodiscard]] std::vector<Put> scattered(const std::vector<Way>& ways, const std::vector<Standing>& there, const Block& in, float step, int most, std::uint32_t seed);

// The ground itself, along a line (or round one point), in one go: what is asked for in metres is what it gets.
struct GroundShape {
    enum class Kind { raise, lower, level, smooth } kind = Kind::raise;
    std::vector<std::array<float, 2>> at; // the line
    float radius = 20.f;                  // as far as it reaches to each side
    float metres = 1.f;                   // raise, lower: by how much in the middle. level: the height at the line's start,
    float metres_end = 1.f;               // and at its end: a ramp between them
};
// How far (x, y) is from the line, and how far along it that is (0..1).
[[nodiscard]] std::pair<float, float> off_line(const std::vector<std::array<float, 2>>& line, float x, float y);
// A tile's 61 x 61 heights, its corner at (x0, y0). was: the height of a point before, also past the tile's edge (two tiles
// that share an edge get the same there). False: nothing of it changes.
bool shape_ground(std::vector<float>& heights, float size, float x0, float y0, const GroundShape& g, const std::function<float(float, float)>& was);

} // namespace omsi::assistant
