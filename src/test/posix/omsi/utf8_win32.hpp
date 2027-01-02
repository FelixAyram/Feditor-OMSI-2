#pragma once
#include <filesystem>
#include <string>
namespace omsi {
inline std::wstring utf8_to_wide(const std::string& s) { return std::filesystem::path(reinterpret_cast<const char8_t*>(s.c_str())).wstring(); }
} // namespace omsi
