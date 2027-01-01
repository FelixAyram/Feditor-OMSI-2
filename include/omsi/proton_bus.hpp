#pragma once

// Buses between OMSI 2 and Proton Bus Simulator (its `buses` mods: text files, .3ds meshes and .png pictures), both ways.
// What its author protected (encrypted .o3d, models that are no plain .3ds) is neither opened nor taken along.
// All of it runs on the calling thread: give it one of its own and look at Progress (omsi/proton_map.hpp).

#include "omsi/proton_map.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace omsi::proton {

struct BusFile {
    std::filesystem::path file; // buses\X.ini / Vehicles\X\Y.bus
    std::string name;
};
[[nodiscard]] std::vector<BusFile> list_proton_buses(const std::filesystem::path& mods_dir); // in <mods>\buses, or the folder itself
[[nodiscard]] std::vector<BusFile> list_omsi_buses(const std::filesystem::path& omsi_root);

struct BusLook { // what would become of it, before doing it (texts already translated)
    bool ok = false;
    std::string why; // not ok: why not
    std::string name;
    std::vector<std::string> passes, lost;
    bool can_manual = false, manual = false; // from Proton: both gearboxes are there to choose from; only the manual one is
};
[[nodiscard]] BusLook look_proton_bus(const std::filesystem::path& ini);
[[nodiscard]] BusLook look_omsi_bus(const std::filesystem::path& omsi_root, const std::filesystem::path& bus);

struct BusImportOptions {
    std::filesystem::path omsi_root, ini;
    std::string folder;     // Vehicles\<folder>, a new one
    bool sounds = true;
    bool manual = false;    // the manual gearbox, where it has one
    std::filesystem::path zip_dir; // not empty: all of it in a .zip there as well, ready to hand on
};
void run_bus_import(const BusImportOptions& opt, Progress& pr); // Progress::out: the .bus

struct BusExportOptions {
    std::filesystem::path omsi_root, bus, mods_dir;
    std::string name;       // buses\<name>.ini and its folder, new ones
    bool sounds = true;
    std::filesystem::path zip_dir;
};
[[nodiscard]] std::filesystem::path default_bus_zip_dir(); // Documents\Feditor\Buses
void run_bus_export(const BusExportOptions& opt, Progress& pr); // Progress::out: the .ini

} // namespace omsi::proton
