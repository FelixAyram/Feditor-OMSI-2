#pragma once
// What the simulation needs to know of the map round the bus: the ground under the wheels, the lanes of the traffic, the
// stops, and what stands in the way. Worked out tile by tile on the worker threads; what is done never changes, so that
// the simulation's thread reads it without waiting.
#include "omsi/vehicle/collision.hpp"
#include "engine/scene.hpp"
#include "omsi/vehicle/oo_vehicle.h"

#include <atomic>
#include <map>

namespace feditor {
struct TileWorld {
    float ox = 0, oy = 0, size = 300;
    std::uint32_t version = 0;
    // the ground: its heights, and the faces of the streets and crossings by squares
    std::vector<float> heights;
    std::vector<float> faces; // 9 floats each, in the tile
    std::vector<std::uint32_t> first, which;
    std::vector<float> lane_top; // by squares: the highest street of the traffic there
    // the faces over and under a place, each into `take`
    template <class F> void each_face(float x, float y, F&& take) const;

    struct Lights {
        std::int64_t object;
        std::string sco;
    };
    std::vector<OoLaneDesc> lanes; // (light_object is set; whether it has a program is asked when they are handed over)
    std::vector<float> points, groups;
    std::vector<Lights> lights;
    struct Stop {
        OoPeopleStop s{};
        std::string name;
    };
    std::vector<Stop> stops;
    struct Thing { // beside the stops: shelters, benches
        OoPeopleObject o{};
        std::string sco;
    };
    std::vector<Thing> things;
    std::vector<OoBox> boxes;
    std::vector<omsi::vehicle::MeshObstacle> walls; // those with a [collision_mesh]
    struct Start {
        std::string name;
        float x, y, z, heading;
    };
    std::vector<Start> starts; // entry points
};
std::shared_ptr<const TileWorld> make_world(Scene& scene, const TileBuild& b);

using Tiles = std::map<TileKey, std::shared_ptr<const TileWorld>>;
// The height to stand on: the highest one at or under top, else the lowest over it. False: nothing known there
bool ground(const Tiles& t, double x, double y, double top, double& z);
double street_top(const Tiles& t, double x, double y); // a little over the highest street there (for the traffic)
// the street nearest to a place, and the way it goes there
bool nearest_lane(const Tiles& t, float x, float y, float reach, V3& at, float& heading);
// the same, of those that go nearly that way, anywhere on them
bool lane_along(const Tiles& t, float x, float y, float reach, float heading, V3& at, float& its);
} // namespace feditor
