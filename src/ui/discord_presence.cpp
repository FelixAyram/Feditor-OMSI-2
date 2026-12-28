#include "ui/discord_presence.hpp"

#include "omsi/logger.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>

namespace omsi::ui::discord {
namespace {

// Feditor's application at discord.com/developers (its name is what the profile shows). Public, no secret.
constexpr const char* kApp = "1586919469291405426";

std::string env(const char* k) {
    char b[128]{};
    const DWORD n = GetEnvironmentVariableA(k, b, sizeof(b));
    return n > 0 && n < sizeof(b) ? std::string(b, n) : std::string();
}

const std::string& app_id() {
    static const std::string s = [] {
        std::string v = env("FEDITOR_DISCORD_APP"); // (to try another application)
        if (v.empty()) v = kApp;
        for (const char c : v)
            if (c < '0' || c > '9') return std::string();
        return v;
    }();
    return s;
}

class Link {
public:
    Link() : began_(std::time(nullptr)), thread_([this] { run(); }) {}
    ~Link() {
        {
            std::lock_guard<std::mutex> g(m_);
            stop_ = true;
        }
        cv_.notify_all();
        thread_.join();
    }
    void want(int doing) { want_.store(doing, std::memory_order_relaxed); } // -1 nothing

private:
    std::atomic<int> want_{-1};
    std::mutex m_;
    std::condition_variable cv_;
    bool stop_ = false;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    bool ready_ = false;
    std::string in_;
    int nonce_ = 0;
    std::time_t began_;
    std::thread thread_;

    void shut() {
        if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        ready_ = false;
        in_.clear();
    }
    bool send(std::uint32_t op, const std::string& json) {
        std::string f(8, '\0');
        const std::uint32_t n = static_cast<std::uint32_t>(json.size());
        std::memcpy(&f[0], &op, 4);
        std::memcpy(&f[4], &n, 4);
        f += json;
        DWORD done = 0;
        if (WriteFile(pipe_, f.data(), static_cast<DWORD>(f.size()), &done, nullptr) && done == f.size()) return true;
        shut();
        return false;
    }
    bool open() {
        for (int i = 0; i < 10 && pipe_ == INVALID_HANDLE_VALUE; ++i) {
            const std::string name = "\\\\.\\pipe\\discord-ipc-" + std::to_string(i);
            pipe_ = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        }
        return pipe_ != INVALID_HANDLE_VALUE && send(0, "{\"v\":1,\"client_id\":\"" + app_id() + "\"}");
    }
    // what Discord has said meanwhile; never waits. false: it hung up
    bool hear() {
        for (;;) {
            DWORD there = 0;
            if (!PeekNamedPipe(pipe_, nullptr, 0, nullptr, &there, nullptr)) return false;
            if (there == 0) break;
            char b[4096];
            DWORD got = 0;
            if (!ReadFile(pipe_, b, (std::min)(there, static_cast<DWORD>(sizeof(b))), &got, nullptr) || got == 0) return false;
            in_.append(b, got);
        }
        while (in_.size() >= 8) {
            std::uint32_t op = 0, n = 0;
            std::memcpy(&op, in_.data(), 4);
            std::memcpy(&n, in_.data() + 4, 4);
            if (n > 1u << 20) return false;
            if (in_.size() < 8u + n) break;
            const std::string body = in_.substr(8, n);
            in_.erase(0, 8u + n);
            if (op == 2) {
                log::info("discord: closed: " + body.substr(0, 200));
                return false;
            }
            if (op == 3 && !send(4, body)) return false;
            if (op == 1 && body.find("\"READY\"") != std::string::npos) {
                ready_ = true;
                log::info("discord: connected"); // (not the account in it)
            }
            if (op == 1 && body.find("\"evt\":\"ERROR\"") != std::string::npos) log::info("discord: " + body.substr(0, 200));
        }
        return true;
    }
    std::string activity(int doing) {
        std::string s = "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"" + std::to_string(++nonce_) + "\",\"args\":{\"pid\":" +
                        std::to_string(GetCurrentProcessId());
        if (doing < 0) return s + "}}";
        const char* now = doing == static_cast<int>(Doing::Driving)   ? "Driving a bus"
                          : doing == static_cast<int>(Doing::Walking) ? "Walking around the map"
                                                                      : "Editing a map";
        s += std::string(",\"activity\":{\"details\":\"") + now + "\",\"state\":\"Free map editor for OMSI 2\"";
        s += ",\"timestamps\":{\"start\":" + std::to_string(static_cast<long long>(began_)) + "}";
        s += ",\"assets\":{\"large_image\":\"https://felixayram.github.io/Feditor-OMSI-2/assets/discord.png\",\"large_text\":\"Feditor\"}";
        s += ",\"buttons\":[{\"label\":\"Download Feditor (free)\",\"url\":\"https://felixayram.github.io/Feditor-OMSI-2/\"},"
             "{\"label\":\"Join our Discord\",\"url\":\"https://discord.gg/9TWQfXzUXG\"}]}}}";
        return s;
    }
    void run() {
        using clock = std::chrono::steady_clock;
        int shown = -1;
        auto next_open = clock::now(), next_say = clock::now();
        std::unique_lock<std::mutex> g(m_);
        while (!stop_) {
            g.unlock();
            const int want = want_.load(std::memory_order_relaxed);
            const auto now = clock::now();
            if (pipe_ == INVALID_HANDLE_VALUE) {
                shown = -1;
                if (want >= 0 && now >= next_open) {
                    next_open = now + std::chrono::seconds(30);
                    (void)open();
                }
            } else if (!hear()) {
                shut();
                next_open = now + std::chrono::seconds(60);
            } else if (ready_ && want != shown && now >= next_say) {
                if (send(1, activity(want))) shown = want;
                next_say = now + std::chrono::seconds(15); // (Discord takes five in 20 s at most)
                if (want < 0) shut();                      // (switched off: nothing left open)
            }
            g.lock();
            cv_.wait_for(g, std::chrono::milliseconds(500), [&] { return stop_; });
        }
        g.unlock();
        shut(); // (Discord takes the activity off by itself)
    }
};

} // namespace

bool available() { return !app_id().empty(); }

void frame(bool on, Doing doing) {
    // (not in automated runs: nobody is using it)
    static const bool may = available() && (env("OMSI_UI_SCRIPT").empty() || !env("FEDITOR_DISCORD_APP").empty()) && env("FEDITOR_EDIT_TEST").empty();
    if (!may) return;
    static bool begun = false;
    if (!on && !begun) return;
    begun = true;
    static Link link;
    link.want(on ? static_cast<int>(doing) : -1);
}

} // namespace omsi::ui::discord
