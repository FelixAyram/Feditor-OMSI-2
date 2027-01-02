#pragma once
// A few quiet threads for reading files and making meshes, the most urgent thing first.
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include <sys/resource.h>
#include <unistd.h>

namespace feditor {
class Jobs {
public:
    explicit Jobs(int threads) {
        for (int i = 0; i < threads; ++i)
            pool_.emplace_back([this] {
                setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);
                run();
            });
    }
    ~Jobs() {
        {
            std::lock_guard lk(mu_);
            stop_ = true;
            todo_.clear();
        }
        cv_.notify_all();
        for (auto& t : pool_) t.join();
    }
    void add(float urgency /* smaller: sooner */, std::function<void()> f) {
        {
            std::lock_guard lk(mu_);
            todo_.emplace(urgency, std::move(f));
        }
        cv_.notify_one();
    }
    void clear() {
        std::lock_guard lk(mu_);
        todo_.clear();
    }
    void wait() { // until nothing is left
        std::unique_lock lk(mu_);
        idle_.wait(lk, [this] { return todo_.empty() && busy_ == 0; });
    }
    std::size_t pending() {
        std::lock_guard lk(mu_);
        return todo_.size() + busy_;
    }

private:
    void run() {
        std::unique_lock lk(mu_);
        for (;;) {
            cv_.wait(lk, [this] { return stop_ || !todo_.empty(); });
            if (stop_) return;
            auto f = std::move(todo_.begin()->second);
            todo_.erase(todo_.begin());
            ++busy_;
            lk.unlock();
            try {
                f();
            } catch (...) { // (a file that cannot be read leaves its thing undrawn, never the app closed)
            }
            f = nullptr;
            lk.lock();
            --busy_;
            if (todo_.empty() && !busy_) idle_.notify_all();
        }
    }
    std::mutex mu_;
    std::condition_variable cv_, idle_;
    std::multimap<float, std::function<void()>> todo_;
    std::size_t busy_ = 0;
    bool stop_ = false;
    std::vector<std::thread> pool_;
};
} // namespace feditor
