#pragma once
// Buildings as a country or a city has measured them: the open 3D city models (CityGML) listed at awesome-citygml
// (https://github.com/OloOcki/awesome-citygml) whose servers give a piece of them without an account, some national maps
// with the height of each building, and any CityGML file the player leaves in a folder. What is read stays on disk.
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "routegen/footprints.hpp"

namespace omsi::routegen {

// Where the player's own CityGML files (.gml, .xml, or a .zip of them) go.
[[nodiscard]] std::filesystem::path city_models_folder(const std::filesystem::path& omsi_root);

// The measured buildings inside the boxes; who: whose they are, to be named. False: none there. Blocking; what has not
// come after some three minutes is left for the next time.
[[nodiscard]] bool measured_buildings(const std::vector<Box>& boxes, const std::filesystem::path& cache, const std::filesystem::path& own,
                                      const std::function<bool()>& stop, std::vector<Footprint>& out, std::set<std::string>& who);

// The buildings of a CityGML file (versions 1 to 3). err: a system of coordinates that is not known here. near_: what
// goes before the names of its pictures (its own address up to the last '/').
[[nodiscard]] bool read_city_gml(const char* text, std::size_t size, std::vector<Footprint>& out, std::string& err, const std::string& near_ = {});

// Whether the place's survey gives pictures of its buildings too.
[[nodiscard]] bool city_pictures(double lat, double lon);
// Each picture brought to this computer: the file it is in (UTF-8), "" where it could not be had. done: how many so far.
[[nodiscard]] std::vector<std::string> bring_pictures(const std::vector<std::string>& images, const std::filesystem::path& cache,
                                                      const std::function<bool()>& stop, const std::function<void(int)>& done);

} // namespace omsi::routegen
