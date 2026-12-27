#pragma once
// Performance profile: "laptop" for weak PCs (2 cores, 4 GB of RAM, an integrated GPU - an AMD A6 laptop), "normal"
// otherwise. FEDITOR_PERF=laptop|normal|auto (default auto: laptop with <= 2 usable CPUs or <= 4.5 GB of RAM).
// The laptop profile (docs/GFX_BACKENDS.md, "Modo laptop"):
//   - first run on such a PC: the heavy Vista options go to cheap values once (sun shadows and light shafts off,
//     256 px textures, small far objects culled, parked cars as boxes, no UI animations, vsync on); later
//     changes made by the user stay;
//   - every run: the 3D scene is drawn at a lower resolution on OpenGL (render scale 0.75 from 900 px high;
//     FEDITOR_RENDER_SCALE overrides) and the sun shadow map is at most 1024 px.
#include <cstdlib>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "omsi/frame_limit.hpp"
#include "omsi/keep_fps.hpp"

namespace omsi::perf {

/// CPUs this process may run on (its affinity: a 2-core laptop, or a test run limited to 2).
inline unsigned usable_cpus() {
    unsigned n = 0;
#ifdef _WIN32
    DWORD_PTR pm = 0, sm = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm) && pm)
        for (DWORD_PTR b = pm; b; b >>= 1) n += static_cast<unsigned>(b & 1);
    if (n == 0) {
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        n = si.dwNumberOfProcessors;
    }
#endif
    return n ? n : 4u;
}

inline double total_ram_gb() {
#ifdef _WIN32
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) return static_cast<double>(ms.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
#endif
    return 16.0;
}

inline bool laptop() {
    static const bool on = [] {
        if (const char* e = std::getenv("FEDITOR_PERF"); e && *e) {
            const char c = static_cast<char>(e[0] | 0x20);
            if (c == 'l') return true;  // laptop / low
            if (c == 'n') return false; // normal
        }
        return usable_cpus() <= 2u || total_ram_gb() <= 4.5;
    }();
    return on;
}

inline std::string describe() {
    return std::string(laptop() ? "laptop" : "normal") + " (cpus=" + std::to_string(usable_cpus()) +
           " ram_GB=" + std::to_string(static_cast<int>(total_ram_gb() + 0.5)) + ")";
}

} // namespace omsi::perf
