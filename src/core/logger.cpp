#include "omsi/path_utf8.hpp"
#include "omsi/logger.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "shell32.lib")

namespace omsi::log {
namespace {

std::mutex g_mutex;
std::ofstream g_file;
std::filesystem::path g_path;
std::chrono::steady_clock::time_point g_last_flush{};
std::uint64_t g_console_suppressed = 0;
bool g_dirty = false;

struct RateKey {
    std::chrono::steady_clock::time_point last{};
    std::uint32_t suppressed = 0;
};
std::unordered_map<std::string, RateKey> g_rate;

constexpr auto kFlushInterval = std::chrono::seconds(1);

bool msg_needs_immediate_flush(std::string_view msg) {
    auto has = [&](const char* s) { return msg.find(s) != std::string_view::npos; };
    return has("PERF") || has("frustum") || has("POPULATE") || has("VP_RAW") || has("hwcal") ||
           has("CAM_HITCH");
}

std::string timestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto t = std::chrono::system_clock::to_time_t(now);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    std::tm tm_buf{};
    localtime_s(&tm_buf, &t);
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S") << '.' << std::setfill('0') << std::setw(3)
        << ms.count();
    return oss.str();
}

bool console_allow(std::string_view msg) {
    std::string key(msg.substr(0, (std::min)(msg.size(), std::size_t{48})));
    const auto now = std::chrono::steady_clock::now();
    auto& slot = g_rate[key];
    if (slot.last.time_since_epoch().count() != 0 && now - slot.last < std::chrono::milliseconds(500)) {
        ++slot.suppressed;
        ++g_console_suppressed;
        return false;
    }
    if (slot.suppressed > 0) {
        std::cerr << "[...] (console suppressed " << slot.suppressed << " similar lines)\n";
        slot.suppressed = 0;
    }
    slot.last = now;
    return true;
}

void flush_file_unlocked(bool force) {
    if (!g_file.is_open() || !g_dirty) return;
    const auto now = std::chrono::steady_clock::now();
    if (!force && g_last_flush.time_since_epoch().count() != 0 && now - g_last_flush < kFlushInterval)
        return;
    g_file.flush();
    g_last_flush = now;
    g_dirty = false;
}

// Periodic FPS / performance telemetry: written to the .log only, never to the console.
bool file_only(std::string_view msg) {
    static constexpr std::string_view kPrefixes[] = {
        "FPSDET",       "PERF60",     "PERF ",         "MEM60",       "HOTSPOTS",
        "MAPPERF",      "draw stats", "STREAM_STATE",  "frustum GH self-test",
    };
    for (const auto p : kPrefixes)
        if (msg.substr(0, p.size()) == p) return true;
    return false;
}

// One line to the console and the file (g_mutex held). Returns whether it asks for a flush now.
bool emit_unlocked(char level, const std::string& line, std::string_view msg) {
    if (!file_only(msg) && console_allow(msg))
        std::cerr << line << '\n';
    if (g_file.is_open()) {
        g_file << line << '\n';
        g_dirty = true;
    }
    return level == 'E' || level == 'W' || msg_needs_immediate_flush(msg);
}

// The lines are written by a thread of their own: the caller only queues the text. Console output (std::cerr to a
// console window) and the file write took milliseconds on the editor's frame whenever a module logged a burst - the
// junction generator logs a line per car link near a kerb on every rebuild. An error or warning is flushed as
// soon as the writer has it, and the crash handler waits for the queue, so the last line before a crash is on disk.
struct QueuedLine {
    std::string line;
    std::size_t msg_off = 0;
    char level = 'I';
};
// (never destroyed: the writer thread is detached and may still wait on these while the process's statics go)
struct WriterQueue {
    std::mutex mu;
    std::condition_variable cv;
    std::condition_variable drained;
    std::vector<QueuedLine> queue;
    std::uint64_t pushed = 0, written = 0;
    bool running = false; // the writer thread is up
    bool stop = false;    // shutdown(): the writer ends once the queue is empty; later lines are written directly
};
WriterQueue& wq() {
    static WriterQueue* q = new WriterQueue();
    return *q;
}

void writer_loop() {
    auto& q = wq();
    std::vector<QueuedLine> batch;
    for (;;) {
        {
            std::unique_lock lk(q.mu);
            // (sleeps until there are lines: no wake-ups of its own that could touch the file while the process ends)
            q.cv.wait(lk, [&] { return !q.queue.empty() || q.stop; });
            if (q.queue.empty() && q.stop) {
                q.running = false;
                q.drained.notify_all();
                return;
            }
            batch.swap(q.queue);
        }
        {
            std::lock_guard lock(g_mutex);
            bool force = false;
            for (const auto& l : batch)
                force |= emit_unlocked(l.level, l.line, std::string_view(l.line).substr(l.msg_off));
            flush_file_unlocked(force); // (else at most once a second, as before; the rest at shutdown / exit)
        }
        {
            std::lock_guard lk(q.mu);
            q.written += batch.size();
        }
        q.drained.notify_all();
        batch.clear();
    }
}

// Wait until every queued line is written (bounded: a stuck disk must not hang the caller forever).
void drain(std::chrono::milliseconds limit) {
    auto& q = wq();
    std::unique_lock lk(q.mu);
    if (!q.running) return;
    const std::uint64_t target = q.pushed;
    q.cv.notify_one();
    q.drained.wait_for(lk, limit, [&] { return q.written >= target || !q.running; });
}

// Drain and end the writer (shutdown): from then on lines are written on the caller's thread.
void stop_writer(std::chrono::milliseconds limit) {
    drain(limit);
    auto& q = wq();
    std::unique_lock lk(q.mu);
    q.stop = true;
    q.cv.notify_all();
    q.drained.wait_for(lk, limit, [&] { return !q.running; });
}

std::atomic<bool> g_off{false};

void write_line(const char* level, std::string_view msg) {
    if (g_off.load(std::memory_order_relaxed)) return;
    std::string line = "[" + timestamp() + "] [" + level + "] ";
    const std::size_t off = line.size();
    line.append(msg.data(), msg.size());
    auto& q = wq();
    bool direct = false;
    {
        std::lock_guard lk(q.mu);
        if (q.stop) direct = true; // (after shutdown: no writer any more)
        if (!direct) {
            if (!q.running) {
                q.running = true;
                std::thread(writer_loop).detach(); // (lives as long as the process or until shutdown())
            }
            q.queue.push_back(QueuedLine{std::move(line), off, level[0]});
            ++q.pushed;
        }
    }
    if (!direct) {
        q.cv.notify_one();
        return;
    }
    // (anything after shutdown: everything queued before it first, then this one, flushed - now. An error is only
    //  queued like the rest: the writer flushes it as soon as it has it, and a crash's own handler waits for the queue)
    drain(std::chrono::milliseconds(2000));
    std::lock_guard lock(g_mutex);
    emit_unlocked(level[0], line, msg);
    flush_file_unlocked(true);
}

std::filesystem::path exe_dir() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path();
}

std::filesystem::path local_appdata_log_dir() {
    wchar_t* appdata = nullptr;
    std::filesystem::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &appdata)) && appdata) {
        out = std::filesystem::path(appdata) / L"OMSI_F4";
        CoTaskMemFree(appdata);
    }
    return out;
}

// Try several writable locations. Returns first path that opens for append.
bool try_open(const std::filesystem::path& path) {
    std::error_code ec;
    const auto parent = path.parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, ec);

    // Rotate oversized logs.
    if (std::filesystem::exists(path, ec)) {
        const auto sz = std::filesystem::file_size(path, ec);
        if (!ec && sz > 32ull * 1024ull * 1024ull) {
            std::filesystem::rename(path, std::filesystem::path(path).concat(".old"), ec);
        }
    }

    g_file.close();
    g_file.clear();
#if defined(_MSC_VER)
    g_file.open(path.wstring(), std::ios::out | std::ios::app);
#else
    g_file.open(path, std::ios::out | std::ios::app);
#endif
    if (!g_file.is_open()) return false;
    g_path = path;
    return true;
}

} // namespace

void init(const std::filesystem::path& log_path) {
    {
        // (opened again after a shutdown: lines go through the writer thread again)
        auto& q = wq();
        std::lock_guard lk(q.mu);
        if (!q.running) q.stop = false;
    }
    std::lock_guard lock(g_mutex);
    g_last_flush = {};
    g_dirty = false;
    g_file.close();
    g_file.clear();

    std::vector<std::filesystem::path> candidates;
    if (!log_path.empty()) {
        candidates.push_back(log_path);
    }
    // 1) Next to the .exe (what users usually expect when they look in the build folder)
    candidates.push_back(exe_dir() / L"logfile.log");
    // 2) Also classic name next to exe
    candidates.push_back(exe_dir() / L"omsi_f4_engine.log");
    // 3) Current working directory (often the project / launch dir)
    {
        std::error_code ec;
        const auto cwd = std::filesystem::current_path(ec);
        if (!ec) {
            candidates.push_back(cwd / L"logfile.log");
            candidates.push_back(cwd / L"omsi_f4_engine.log");
        }
    }
    // 4) %LOCALAPPDATA%\OMSI_F4\logfile.log (always writable for the user)
    {
        const auto dir = local_appdata_log_dir();
        if (!dir.empty())
            candidates.push_back(dir / L"logfile.log");
    }

    bool opened = false;
    for (const auto& c : candidates) {
        if (try_open(c)) {
            opened = true;
            break;
        }
    }

    if (opened) {
        g_file << "\n=== session start " << timestamp() << " ===\n";
        g_file << "log_file=" << omsi::path_utf8(g_path) << "\n";
        g_file.flush();
        g_last_flush = std::chrono::steady_clock::now();
        g_dirty = false;
        // Always print where the file is (not rate-limited).
        std::cerr << "[" << timestamp() << "] [INFO] log file OPEN: " << omsi::path_utf8(g_path) << '\n';
    } else {
        g_path.clear();
        std::cerr << "[" << timestamp()
                  << "] [ERROR] log file FAILED to open (tried exe dir, cwd, LocalAppData)\n";
    }
}

void shutdown() {
    stop_writer(std::chrono::milliseconds(3000)); // (the queued lines first, then the writer ends)
    std::lock_guard lock(g_mutex);
    if (g_file.is_open()) {
        if (g_console_suppressed > 0)
            g_file << "(session console suppressed total=" << g_console_suppressed << ")\n";
        g_file << "=== session end " << timestamp() << " ===\n";
        g_file.flush();
        g_file.close();
        g_dirty = false;
    }
}

void set_off(const bool off) {
    if (off == g_off.load()) return;
    if (off) {
        info("the log is turned off (Ajustes > Interfaz)");
        flush();
    }
    g_off.store(off);
    if (!off) info("the log is turned on again");
}

bool is_off() { return g_off.load(std::memory_order_relaxed); }

void trace(std::string_view msg) { write_line("TRACE", msg); }
void info(std::string_view msg) { write_line("INFO", msg); }
void warn(std::string_view msg) { write_line("WARN", msg); }
void error(std::string_view msg) { write_line("ERROR", msg); }

void flush() {
    drain(std::chrono::milliseconds(2000));
    std::lock_guard lock(g_mutex);
    flush_file_unlocked(true);
}

std::filesystem::path log_path() { return g_path; }

} // namespace omsi::log
