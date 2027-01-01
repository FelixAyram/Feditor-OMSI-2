#pragma once
// A vehicle's shape in a few boxes, for who does not have it: made from the parts of its collision mesh
// (omsi/vehicle/collision.hpp, MeshShape::parts: a slab per face) or from its one bounding box. And the fingerprint that
// tells whether two people have the same file. The model itself is never sent.
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include "omsi/online/wire.hpp"

namespace omsi::online {

// At most kParts boxes that fill what those parts enclose, seen from the side and from above. {}: nothing to see.
[[nodiscard]] std::vector<Part> shape_of(const std::vector<Part>& parts);
[[nodiscard]] double volume_of(const std::vector<Part>& boxes); // m3, each on its own

[[nodiscard]] std::uint64_t print_of(std::string_view bytes, std::uint64_t so_far = 0xcbf29ce484222325ull); // (FNV-1a: to tell apart, not to prove)
// Of a vehicle: its .bus or .ovh and the model file it names. 0: it cannot be read.
[[nodiscard]] std::uint64_t print_of_vehicle(const std::filesystem::path& bus, const std::filesystem::path& model_cfg);

enum class Match { same, other, missing }; // he has the same; one of that name that is not it; none
[[nodiscard]] Match match(const Card& theirs, bool there, std::uint64_t mine);

} // namespace omsi::online
