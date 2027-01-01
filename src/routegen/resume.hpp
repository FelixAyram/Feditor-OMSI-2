#pragma once
// What was being generated when the program was closed, or the computer went off: <OMSI>\.feditor\retomar_<n>.txt says
// what had been asked for, from when it starts until it ends or is stopped. Taken up again it is made from its beginning,
// with what was downloaded and the crossings as they were arranged (both are kept): only its tiles are made again.
// (route_map_gen_resume.inc.cpp)
#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "omsi/route_map_gen.hpp"

namespace omsi::routegen {

// In a new map's folder until it is finished: the folder is the generator's own, and may be put aside.
inline constexpr const char* kHalfMade = "feditor_a_medias.txt";

struct CutJob {
    enum Kind { make, update, extend } kind = make;
    std::filesystem::path file;
    std::string folder, friendly;
    std::vector<std::pair<std::int32_t, std::int32_t>> tiles; // (extend)
};
// What was cut and can be gone on with. A map an enlargement was being put into is first put back as it was before.
[[nodiscard]] std::vector<CutJob> cut_jobs(const std::filesystem::path& omsi_root);
// Starts it again. "" = it runs; else why not (translated). A map half made goes to .feditor\cortado\<Name>, it is not deleted.
std::string resume_cut(Job& job, const std::filesystem::path& omsi_root, const CutJob& c);
void forget_cut(const CutJob& c); // (what is on the disk stays as it is)
// The enlargements that were cut: their tiles out of the map unless they are all in, their folders deleted.
void undo_cut_extensions(const std::filesystem::path& omsi_root);

} // namespace omsi::routegen
