#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

namespace omsi::log {

void init(const std::filesystem::path& log_path = {});
void shutdown();
void flush();
/// Nothing more is written (neither the file nor the console) until it is turned on again; a crash report still is.
void set_off(bool off);
[[nodiscard]] bool is_off();

void trace(std::string_view msg);
void info(std::string_view msg);
void warn(std::string_view msg);
void error(std::string_view msg);

[[nodiscard]] std::filesystem::path log_path();

} // namespace omsi::log
