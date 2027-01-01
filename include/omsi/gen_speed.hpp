#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "omsi/gen_time.hpp"

// What gen_time.hpp needs to know of this PC. The internet is measured on what Feditor downloads anyway, the disk with one
// small file written and taken away again, once a session, on a thread of its own.
namespace omsi::gen_speed {

// root: the game's folder (its disk is the one measured; what was learned is kept under its .feditor). Never waits.
[[nodiscard]] GenSpeed now(const std::filesystem::path& root);

// A map begins / ended (whole, not cancelled): what it took against what was said teaches the next estimate.
void began(const std::filesystem::path& root, double said_s);
void ended(bool whole);
// Seconds left of the one being made, by what was said when it began; -1 when nothing was said or it is past it.
[[nodiscard]] double left();

// Of those files, how many are not there yet. Looked up on a thread of its own, again when the list changes; until the
// first answer, all of them.
[[nodiscard]] int missing(const std::vector<std::filesystem::path>& files);

// "45 s", "3 min", "1 h 20 min"
[[nodiscard]] std::string span(double seconds);
// "Va a tardar unos 3 min: 40 s de descarga (5.2 MB/s), 2 min de armado y 10 s de disco (180 MB/s)."
[[nodiscard]] std::string told(const GenTime& t, const GenSpeed& s);

} // namespace omsi::gen_speed
