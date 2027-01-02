#pragma once
// A vehicle's numbers (mass, axles, size, turning circle, and the constants of its scripts: engine, gearbox, brakes...) read
// from its .bus and its [constfile]s, and changed only in a copy of one's own beside it: "<bus>_<name>.bus" and, if a constant
// changes, a copy of its file too. What its author made is never written to; the model, sounds and scripts stay shared.
// Needs neither Windows nor a map: src/test/vehicle_tune_test.cpp.
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace omsi::vehicle_tune {

struct Number {
    std::string name; // "mass_t", "axle1_spring", "const:engine_maxpower"
    double value = 0;
    std::string about; // what it is, with its unit ("": a constant of its scripts)
};
struct Vehicle {
    std::filesystem::path bus;
    std::string maker, model;
    std::vector<Number> numbers;
};
[[nodiscard]] std::string read(const std::filesystem::path& bus, Vehicle& v); // "": read

struct File {
    std::filesystem::path at;
    std::string bytes;
};
// The files that the copy needs, not written yet: to say what it will do before it is allowed. "": ready.
[[nodiscard]] std::string prepare(const std::filesystem::path& bus, const std::string& name, const std::vector<std::pair<std::string, double>>& changes, std::vector<File>& files);
// None of them may be there already; if one fails, the others are taken away. "": done.
[[nodiscard]] std::string write(const std::vector<File>& files);

} // namespace omsi::vehicle_tune
