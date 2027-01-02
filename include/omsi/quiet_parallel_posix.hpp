#pragma once
// quiet_parallel.hpp without Windows nor std::execution (the NDK's libc++ has none): a few threads share the work, the
// caller among them. A phone has 2 to 4 fast processors and the picture needs one: never more than 3 helpers.
#include <algorithm>
#include <atomic>
#include <exception>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>

#include <sys/resource.h>
#include <unistd.h>

namespace omsi {

struct BelowNormal {
    BelowNormal() = default;
};

template <class It, class Fn>
void for_each_quiet(It first, It last, Fn fn) {
    const auto n = static_cast<std::size_t>(std::distance(first, last));
    if (n == 0) return;
    const std::size_t hw = (std::max)(1u, std::thread::hardware_concurrency());
    const std::size_t helpers = (std::min)({n - 1, hw / 2, std::size_t{3}});
    std::atomic<std::size_t> next{0};
    std::exception_ptr failed;
    std::mutex mu;
    const auto work = [&] {
        for (std::size_t i; (i = next.fetch_add(1)) < n;) {
            try {
                fn(*std::next(first, static_cast<std::ptrdiff_t>(i)));
            } catch (...) {
                std::lock_guard lock(mu);
                if (!failed) failed = std::current_exception();
            }
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(helpers);
    for (std::size_t i = 0; i < helpers; ++i)
        threads.emplace_back([&] {
            setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 10);
            work();
        });
    work();
    for (auto& t : threads) t.join();
    if (failed) std::rethrow_exception(failed);
}

} // namespace omsi
