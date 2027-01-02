#pragma once
// BeamNG's compiled models (.cdae, version 31). The format is as Blender_BeamNG_CDAE by Paul Hirch (MIT) describes it.
#include "beamng/bng_dae.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace omsi::beamng_map {

// Its visible details, the finest first; nullopt when it is another version or not whole.
std::optional<bng::DaeShape> read_cdae(const std::vector<std::uint8_t>& bytes);

} // namespace omsi::beamng_map
