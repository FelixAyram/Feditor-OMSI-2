#pragma once
// The editor's window as Ajustes > Pantalla has it: a window of a given size, the whole monitor without borders, or full
// screen at a resolution and refresh rate of its own. The first two are ui/monitors.hpp's; here is the third, the question
// after changing to it ("¿Conservar cambios?", back by itself after 15 s) and what is kept (feditor_display.txt, beside
// feditor_monitors.txt). A new resolution is written only once it was accepted.
#include <string>
#include <vector>

struct GLFWwindow;

namespace omsi::ui::display {

enum class Kind { Window, Borderless, Exclusive };
struct Mode {
    int w = 0, h = 0, hz = 0;
    bool operator==(const Mode& o) const { return w == o.w && h == o.h && hz == o.hz; }
};
struct Choice {
    Kind kind = Kind::Window;
    std::string monitor; // monitors::Monitor::key; "" = the one it is on
    Mode mode;           // Exclusive: all of it (hz 0 = the usual); Window: its inside, 0 = as it is
};

// What the monitor can show, the largest first. Asked of Windows every time: keep it.
std::vector<Mode> modes(const std::string& monitor);
Choice now(GLFWwindow* window = nullptr); // as it is (the window: the last one given to tick)

void ask(const Choice& c); // done by the next tick
bool exclusive();          // full screen at its own resolution
void leave(GLFWwindow* window); // out of it, to the window it was (F11, another monitor chosen in the menu)

// Once per frame outside the interface's frame: does what was asked, goes back when nobody answered, and lets go of the
// screen while another program is in front.
void tick(GLFWwindow* window);

bool confirming(int& seconds_left); // is the question up?
void keep();
void go_back();

} // namespace omsi::ui::display
