#pragma once
// Ready-made shapes for "Make mesh" (Shift+A): plane, cube, circle... centred on X / Y, standing on z = 0.
#include <array>
#include <vector>

namespace omsi::editor {

enum MeshShape {
    kShapePlane, kShapeCube, kShapeCircle, kShapeSphere, kShapeCylinder, kShapeCone, kShapeTorus,
    kShapeGable, kShapeHip, kShapeRamp, kShapeStairs, kShapeArch, kMeshShapes
};

struct MeshShapeOpt {
    int kind = kShapeCube;
    float size[3] = {2.f, 2.f, 2.f}; // metres
    int seg = 24;                    // sides / steps
};

struct MeshShapeData {
    std::vector<std::array<float, 3>> v;
    std::vector<std::array<int, 3>> t; // counter-clockwise from outside
};

[[nodiscard]] MeshShapeOpt mesh_shape_default(int kind);
[[nodiscard]] MeshShapeData make_mesh_shape(const MeshShapeOpt& opt);

} // namespace omsi::editor
