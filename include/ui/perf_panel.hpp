#pragma once
// The performance panel on the 3D view (Vista > Rendimiento, the FPS button of the menu bar, Ctrl+Shift+O): frames per
// second now, average, lowest, highest and 1 % low, the milliseconds of the processor and of the card, their use and the memory.

#include <cstdint>
#include <string>

namespace omsi::ui {

struct PerfFrame {
    double cpu_ms = 0.0; // the editor's own work of the frame (without waiting for the card or the screen)
    double gpu_ms = 0.0;
};

struct PerfFacts { // asked for once a second while the panel is open
    std::string card;
    std::uint64_t vram_used_mb = 0, vram_budget_mb = 0;
};

// One call per frame; the frame's length is measured here. mode: 0 off, 1 whole, 2 small (changed by its own menu).
// Returns whether the mode was changed.
bool draw_perf_panel(int& mode, const PerfFrame& f, PerfFacts (*facts)(void*), void* user);

namespace graphics_card {
struct Info {
    std::string name;
    std::uint64_t own_mb = 0; // its own memory
};
// The card the editor draws with (the first real one of the PC; FEDITOR_ADAPTER chooses another).
[[nodiscard]] Info info();
} // namespace graphics_card

} // namespace omsi::ui
