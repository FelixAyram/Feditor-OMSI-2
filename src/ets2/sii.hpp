#pragma once
// The game's text definitions (.sii, .sui): units with named values.

#include "ets2/archive.hpp"

#include <unordered_map>

namespace omsi::ets2 {

struct Unit {
    std::string kind, name; // road_look, road.ger1
    std::unordered_map<std::string, std::vector<std::string>> v; // an array's values one after another, strings without quotes
    [[nodiscard]] const std::string& one(const std::string& k) const;
    [[nodiscard]] const std::vector<std::string>& all(const std::string& k) const;
    [[nodiscard]] double num(const std::string& k, double other = 0) const;
};
[[nodiscard]] double sii_number(const std::string& s); // 1.5, 12, &3f800000

// locked: the text was encrypted or scrambled (and is left alone)
[[nodiscard]] std::vector<Unit> parse_sii(const std::string& text, bool* locked = nullptr);
[[nodiscard]] std::vector<Unit> load_sii(Files& f, const std::string& path, int* locked = nullptr); // with what it @includes
[[nodiscard]] std::vector<Unit> load_defs(Files& f, const std::string& dir, const std::string& start, int* locked = nullptr); // def/world/road_look*.sii

} // namespace omsi::ets2
