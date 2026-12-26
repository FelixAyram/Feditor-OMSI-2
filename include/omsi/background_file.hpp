#pragma once

// A text log written by a thread of its own: the caller only adds text, in memory. Writing it where it was measured
// (the editor's main thread) made a slow disk part of the measurement: a flush could take tens of ms.
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace omsi {

class BackgroundFile {
public:
    BackgroundFile() = default;
    BackgroundFile(const BackgroundFile&) = delete;
    BackgroundFile& operator=(const BackgroundFile&) = delete;
    ~BackgroundFile() { close(); }

    [[nodiscard]] bool is_open() const { return open_; }

    // Starts the file again, empty (append: goes on at its end). (A path that cannot be written is found out by the thread: its text is dropped.)
    void open(const std::filesystem::path& path, const bool append = false) {
        close();
        open_ = true;
        quit_ = false;
        thread_ = std::thread([this, path, append] { run(path, append); });
    }

    template <class T>
    BackgroundFile& operator<<(const T& v) {
        if (open_) text_ << v;
        return *this;
    }

    // What was added so far goes to the thread (without it, at the latest when the file is closed)
    void flush() {
        std::string s = text_.str();
        if (s.empty()) return;
        text_.str({});
        {
            std::lock_guard<std::mutex> lk(mu_);
            waiting_ += s;
        }
        cv_.notify_one();
    }

    // Waits until all of it is written
    void close() {
        if (!open_) return;
        flush();
        {
            std::lock_guard<std::mutex> lk(mu_);
            quit_ = true;
        }
        cv_.notify_one();
        if (thread_.joinable()) thread_.join();
        open_ = false;
    }

private:
    void run(const std::filesystem::path& path, const bool append) {
        std::ofstream f;
        try {
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            f.open(path, std::ios::out | (append ? std::ios::app : std::ios::trunc));
        } catch (...) {
        }
        std::string s;
        for (;;) {
            bool last = false;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&] { return quit_ || !waiting_.empty(); });
                s.swap(waiting_);
                last = quit_;
            }
            if (f.is_open() && !s.empty()) {
                f.write(s.data(), static_cast<std::streamsize>(s.size()));
                f.flush();
            }
            s.clear();
            if (last) return;
        }
    }

    std::ostringstream text_; // the caller's
    bool open_ = false;       // the caller's
    std::mutex mu_;
    std::condition_variable cv_;
    std::string waiting_;
    bool quit_ = false;
    std::thread thread_;
};

} // namespace omsi
