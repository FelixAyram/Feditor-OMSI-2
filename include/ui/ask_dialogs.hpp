#pragma once
// The two questions the editor asks by itself (drawn by src/ui/detail/ask_dialogs.inc.cpp): once per map, whether to
// set the graphics for this PC; after some real use, whether to give the project a star. The run loop says every frame
// where things are. Remembered in feditor_asks.txt, beside the settings.

#include <string>

namespace omsi::ui {

struct AskFrame {
    std::string map;       // the map's folder name, empty = nothing is asked
    bool ready = false;    // the map is open and nothing is loading
    bool driving = false;  // in a bus: nothing is shown
    bool notice = false;   // the update or the news window is up
};
inline AskFrame g_ask_frame;

} // namespace omsi::ui
