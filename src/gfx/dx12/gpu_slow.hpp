#pragma once
// A line in the log for each call into the driver that took long, with what it was for: making and freeing video memory
// holds up every thread that talks to the driver, the one drawing the picture too.
#include <chrono>
#include <cstdint>
#include <string>

#include "omsi/logger.hpp"

namespace omsi::gfx::dx12 {
struct GpuSlow {
    const char* what;
    std::uint64_t bytes;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    explicit GpuSlow(const char* w, std::uint64_t b = 0) : what(w), bytes(b) {}
    GpuSlow(const GpuSlow&) = delete;
    GpuSlow& operator=(const GpuSlow&) = delete;
    ~GpuSlow() {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (ms < 6.0) return;
        try {
            omsi::log::info(std::string("GPU_SLOW ") + what + " ms=" + std::to_string(ms) + " mb=" + std::to_string(bytes >> 20));
        } catch (...) {
        }
    }
};
} // namespace omsi::gfx::dx12
