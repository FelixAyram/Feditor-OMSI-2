// omsi::log for Android (src/core/logger.cpp writes beside the .exe and to a Windows console): logcat, and a file in the
// app's own storage that the user can share from the "Acerca de" screen.
#include "omsi/logger.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace omsi::log {
namespace {
std::mutex g_mu;
std::ofstream g_file;
std::filesystem::path g_path;
std::size_t g_written = 0;
bool g_off = false;
constexpr std::size_t k_max_bytes = 4u << 20; // (a phone's storage is small: the file begins anew)

void line(char level, std::string_view msg) {
    if (g_off) return;
#ifdef __ANDROID__
    const int prio = level == 'E' ? ANDROID_LOG_ERROR : level == 'W' ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
    if (level != 'T') __android_log_print(prio, "Feditor", "%.*s", static_cast<int>(msg.size()), msg.data());
#else
    static const bool every = std::getenv("FEDITOR_LOG") != nullptr;
    if (level == 'E' || level == 'W' || (every && level == 'I')) std::fprintf(stderr, "[%c] %.*s\n", level, static_cast<int>(msg.size()), msg.data());
#endif
    std::lock_guard lock(g_mu);
    if (!g_file.is_open()) return;
    if (g_written > k_max_bytes) {
        g_file.close();
        g_file.open(g_path, std::ios::trunc);
        g_written = 0;
    }
    char t[32]{};
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    std::strftime(t, sizeof t, "%H:%M:%S", &tm);
    g_file << t << " [" << level << "] " << msg << '\n';
    g_written += msg.size() + 14;
    if (level == 'E' || level == 'W') g_file.flush();
}
} // namespace

void init(const std::filesystem::path& p) {
    std::lock_guard lock(g_mu);
    g_path = p;
    g_written = 0;
    g_file.close();
    if (!p.empty()) g_file.open(p, std::ios::trunc);
}
void shutdown() {
    std::lock_guard lock(g_mu);
    g_file.close();
}
void flush() {
    std::lock_guard lock(g_mu);
    if (g_file.is_open()) g_file.flush();
}
void set_off(bool off) { g_off = off; }
bool is_off() { return g_off; }
void trace(std::string_view m) { line('T', m); }
void info(std::string_view m) { line('I', m); }
void warn(std::string_view m) { line('W', m); }
void error(std::string_view m) { line('E', m); }
std::filesystem::path log_path() { return g_path; }

} // namespace omsi::log
