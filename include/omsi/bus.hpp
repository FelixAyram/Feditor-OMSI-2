#pragma once

#include "omsi/bus_types.hpp"

#include <filesystem>
#include <optional>

namespace omsi::bus {

[[nodiscard]] std::optional<BusDocument> load_bus(const std::filesystem::path& path); // (a train, .zug: its first car)
// The cars of a train (Trains\*.zug), the first one first; anything else: the file itself.
[[nodiscard]] std::vector<std::filesystem::path> train_cars(const std::filesystem::path& path);
[[nodiscard]] bool is_train(const std::filesystem::path& path);

[[nodiscard]] std::filesystem::path resolve_model_cfg_path(const BusDocument& bus);

} // namespace omsi::bus
