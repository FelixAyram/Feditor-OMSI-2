#pragma once
// The PC's monitors: where the editor opens, its window over a whole one without borders, and which is the second one
// (ui/second_window.hpp). FEDITOR_FAKE_MONITORS=2 shows the main one as two halves, to try it all with a single one.
// The choices are kept in feditor_monitors.txt, beside omsi_f4_editor.cfg.
#include <string>
#include <vector>

struct GLFWwindow;
struct HWND__;

namespace omsi::ui::monitors {

struct Monitor {
    std::string key;   // what is saved: \\.\DISPLAY1
    std::string label; // "1: DELL U2720Q  2560 x 1440"
    int x = 0, y = 0, w = 0, h = 0;     // all of it, in the desktop's pixels
    int wx = 0, wy = 0, ww = 0, wh = 0; // without the taskbar
    bool main = false;
};
std::vector<Monitor> list(); // the main one first
Monitor of_window(HWND__* window); // the one it covers most of

enum class Put { Tools, View, Both }; // what the second monitor has
struct Prefs {
    std::string open;       // "" = where Windows puts it
    bool open_full = false; // over the whole of it, without borders
    bool second_on = false;
    std::string second;     // "" = the one the editor is not on
    Put put = Put::Both;
};
Prefs& prefs();
void save();
// The monitor saved as `key`; when it is not there any more, the main one.
Monitor find(const std::string& key);

// Full screen without borders over the monitor the window is on, or over the one given; and back to where it was.
bool full();
void set_full(GLFWwindow* window, bool on, const Monitor* where = nullptr);
void ask_full(const std::string& key); // from a menu: done by the loop, with take_ask
bool take_ask(Monitor& out);
void place_first(GLFWwindow* window); // a window just made, still hidden: where the choices say

} // namespace omsi::ui::monitors
