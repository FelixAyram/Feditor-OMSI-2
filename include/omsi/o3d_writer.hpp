#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "omsi/o3d_faces.hpp"
#include "omsi/o3d_format.hpp"

namespace omsi::o3d {

struct WritableMesh {
    std::vector<Vertex> vertices;
    std::vector<TriangleU32> triangles; // material in .material
    std::vector<Material> materials;
    // the vertices are the editor's Z-up (x east, y north, z up): written as OMSI reads them, Y-up (x, up, north)
    // with the winding turned round, plus the Y<->Z 0x79 block Blender-O3D-IO exports carry (as Felix's crossings)
    // - written as they were, Omsi.exe stood the model on its edge
    bool z_up = false;
};

// Unencrypted v4. No 0x79 (verts already OMSI Z-up). Returns false on empty mesh.
[[nodiscard]] bool write_o3d_file(const std::filesystem::path& path, const WritableMesh& mesh);

} // namespace omsi::o3d
