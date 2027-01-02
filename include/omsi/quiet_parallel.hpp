#pragma once
#ifndef _WIN32
#include "omsi/quiet_parallel_posix.hpp" // (no std::execution nor windows.h on Android)
#else
// Work on every processor that must not take the picture's turn. std::execution::par runs on Windows' own pool at normal
// priority, as many threads as processors: while textures and objects were read during a drive, the threads the frame
// waits for lost whole turns to them. Each piece runs below normal here, and the pool's thread is given back as it was.
#include <algorithm>
#include <execution>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace omsi {

struct BelowNormal {
    int was = GetThreadPriority(GetCurrentThread());
    bool on = was > THREAD_PRIORITY_BELOW_NORMAL && SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    BelowNormal() = default;
    ~BelowNormal() {
        if (on) SetThreadPriority(GetCurrentThread(), was);
    }
    BelowNormal(const BelowNormal&) = delete;
    BelowNormal& operator=(const BelowNormal&) = delete;
};

// As std::for_each(std::execution::par, ...). The caller helps too, at its own priority.
template <class It, class Fn>
void for_each_quiet(It first, It last, Fn fn) {
    const DWORD caller = GetCurrentThreadId();
    std::for_each(std::execution::par, first, last, [&fn, caller](auto& x) {
        if (GetCurrentThreadId() == caller) return static_cast<void>(fn(x));
        const BelowNormal quiet;
        fn(x);
    });
}

} // namespace omsi

#endif // _WIN32
