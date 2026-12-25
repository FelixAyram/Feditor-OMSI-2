#pragma once

// What a bus's drawn wheel is like, from its meshes: where its middle is, how big and wide it is, whether it is
// a twin, and where the disc ends and the rubber begins (by the textures' names and colours along the radius).

#include <cstdint>
#include <string>
#include <vector>

namespace omsi::vehicle {

// One mesh of the wheel in the wheel's own frame: x along the axle (to the right), y ahead, z up, metres.
struct WheelMeshPart {
    std::vector<float> pos;          // x y z a vertex
    std::vector<float> uv;           // u v a vertex
    std::vector<std::uint32_t> tri;  // 3 vertices a face
    std::vector<int> tex;            // per face: its texture (index into the textures, -1 none)
};

struct WheelTexture {
    std::string name; // file name, any case
    std::uint32_t width = 0, height = 0;
    std::vector<std::uint8_t> rgba; // empty: not read
};

struct WheelShape {
    bool ok = false;
    float centre[3]{};  // in the frame of the parts
    float radius = 0.f; // the rubber's
    float rim = 0.f;    // where it begins
    float width = 0.f;  // of one tyre
    float gap = -1.f;   // between twins, -1 a single tyre
    float tilt_deg = 0.f;   // of the mesh's own axis against the axle
    float rim_sure = 0.f;   // 0..1 how clearly the disc and the rubber differ (0: the radius is the usual share)
    std::vector<std::vector<std::uint8_t>> rubber; // per part, per face: 1 rubber, 0 disc
};

// usual_rim: the disc's radius when the pictures do not tell (0: 61 % of the wheel's).
[[nodiscard]] WheelShape detect_wheel(const std::vector<WheelMeshPart>& parts, const std::vector<WheelTexture>& textures,
                                      float usual_rim = 0.f);

} // namespace omsi::vehicle
