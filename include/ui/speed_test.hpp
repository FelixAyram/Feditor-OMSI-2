#pragma once
// The quick speed test (Ajustes > Graficos > Probar velocidad, and the question of a new map): the run loop flies the
// camera and measures (src/app/detail/modules/mod_speed_test.inc.cpp), the panel shows it (ask_dialogs.inc.cpp).

#include <string>
#include <vector>

namespace omsi::map {
struct EditorUiSettings;
}

namespace omsi::ui {

class EditorSidePanel;

struct SpeedTest {
    struct Try {
        int quality = 0;
        float avg = 0.f, low1 = 0.f; // frames per second
    };
    bool request = false; // asked for by the interface
    bool cancel = false;
    bool running = false;     // the camera is the test's: no editing, no keys, no settings written
    bool block_keys = false;  // (until Esc is let go, too)
    int quality = 0;          // being tried
    float progress = 0.f, fps = 0.f;
    std::vector<Try> tries;
    bool finished = false;    // the result is there to be shown
    bool measured = false;    // false: nothing could be measured, best is the card's recommendation
    bool good = false;        // best runs well
    int best = 0;
    std::string refused;      // why it did not start
};
inline SpeedTest g_speed_test;

// The quality preset q on the panel and the settings (as its button in Ajustes > Graficos).
void apply_quality(EditorSidePanel& panel, map::EditorUiSettings& settings, int q);
// The same settings again after they were put back by hand: the tiles, and the textures if their limit changed.
void reapply_graphics(EditorSidePanel& panel, map::EditorUiSettings& settings, bool textures);
[[nodiscard]] int recommended_for_this_pc();

} // namespace omsi::ui
