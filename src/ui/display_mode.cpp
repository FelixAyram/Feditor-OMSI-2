#include "ui/display_mode.hpp"

#include "omsi/logger.hpp"
#include "omsi/options.hpp"
#include "omsi/utf8_win32.hpp"
#include "ui/monitors.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>

namespace omsi::ui::display {
namespace {

using Clock = std::chrono::steady_clock;
constexpr int kSeconds = 15;

GLFWwindow* g_window = nullptr;
std::optional<Choice> g_ask;
std::optional<Choice> g_back;   // to go back to at the next tick
std::optional<Choice> g_before; // what to go back to while the question is up
Clock::time_point g_until;
bool g_exclusive = false;
Choice g_now;        // while exclusive
int g_rect[4]{};     // the window before it
bool g_was_max = false;
bool g_started = false; // what was kept is applied
double g_other_since = -1.0;
bool g_had_focus = false; // since it was last put up

std::filesystem::path file() { return options::editor_ui_prefs_path().parent_path() / "feditor_display.txt"; }

// (the halves FEDITOR_FAKE_MONITORS makes of one monitor are "\\.\DISPLAY1#2")
bool fake(const std::string& key) { return key.find('#') != std::string::npos; }

GLFWmonitor* glfw_monitor(const std::string& key) {
    int n = 0;
    GLFWmonitor** all = glfwGetMonitors(&n);
    for (int i = 0; i < n; ++i)
        if (const char* a = glfwGetWin32Adapter(all[i]); a && key == a) return all[i];
    return nullptr;
}

void write(const Choice& c) {
    // where the editor opens the next time: monitors.hpp's file has the window and the borderless one
    auto& p = monitors::prefs();
    p.open_full = c.kind == Kind::Borderless;
    if (c.kind != Kind::Window && !c.monitor.empty()) p.open = c.monitor;
    monitors::save();
    std::ofstream f(file(), std::ios::trunc);
    if (c.kind == Kind::Exclusive) f << "exclusive " << c.mode.w << ' ' << c.mode.h << ' ' << c.mode.hz << ' ' << c.monitor << '\n';
    if (c.kind == Kind::Window && c.mode.w > 0) f << "window " << c.mode.w << ' ' << c.mode.h << '\n';
}

std::optional<Choice> read() {
    std::ifstream f(file());
    std::string kind;
    Choice c;
    if (!(f >> kind >> c.mode.w >> c.mode.h) || c.mode.w < 640 || c.mode.h < 480 || c.mode.w > 16384 || c.mode.h > 16384) return {};
    if (kind == "window") return c;
    if (kind != "exclusive" || !(f >> c.mode.hz)) return {};
    std::getline(f >> std::ws, c.monitor);
    while (!c.monitor.empty() && (c.monitor.back() == '\r' || c.monitor.back() == ' ')) c.monitor.pop_back();
    c.kind = Kind::Exclusive;
    // only what that monitor still has: another one may be plugged in there now
    const auto all = modes(c.monitor);
    if (std::find(all.begin(), all.end(), c.mode) == all.end()) return {};
    return c;
}

bool go_exclusive(GLFWwindow* window, const Choice& c) {
    GLFWmonitor* mon = fake(c.monitor) ? nullptr : glfw_monitor(c.monitor);
    if (!mon || c.mode.w <= 0 || c.mode.h <= 0) return false;
    if (!g_exclusive) {
        if (monitors::full()) monitors::set_full(window, false);
        g_was_max = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) != 0;
        if (g_was_max) glfwRestoreWindow(window);
        glfwGetWindowPos(window, &g_rect[0], &g_rect[1]);
        glfwGetWindowSize(window, &g_rect[2], &g_rect[3]);
    }
    // (GLFW would put the window away whenever it is not in front, the editor's own dialogs included: tick does it)
    glfwSetWindowAttrib(window, GLFW_AUTO_ICONIFY, GLFW_FALSE);
    glfwSetWindowMonitor(window, mon, 0, 0, c.mode.w, c.mode.h, c.mode.hz > 0 ? c.mode.hz : GLFW_DONT_CARE);
    g_exclusive = glfwGetWindowMonitor(window) != nullptr;
    g_now = c;
    g_other_since = -1.0;
    g_had_focus = false;
    log::info("display: exclusive " + std::to_string(c.mode.w) + "x" + std::to_string(c.mode.h) + "@" + std::to_string(c.mode.hz) +
              (g_exclusive ? "" : " FAILED"));
    return g_exclusive;
}

void size_window(GLFWwindow* window, const Choice& c) {
    if (c.mode.w <= 0 || c.mode.h <= 0) return;
    const auto m = c.monitor.empty() ? monitors::of_window(glfwGetWin32Window(window)) : monitors::find(c.monitor);
    if (m.w <= 0) return;
    if (glfwGetWindowAttrib(window, GLFW_MAXIMIZED)) glfwRestoreWindow(window);
    int l = 0, t = 0, r = 0, b = 0;
    glfwGetWindowFrameSize(window, &l, &t, &r, &b);
    const int w = (std::min)(c.mode.w, m.ww - l - r), h = (std::min)(c.mode.h, m.wh - t - b);
    if (w < 200 || h < 200) return;
    for (int k = 0; k < 2; ++k) { // (the second time with the size another monitor's scale left it)
        glfwSetWindowPos(window, m.wx + (m.ww - w - l - r) / 2 + l, m.wy + (m.wh - h - t - b) / 2 + t);
        glfwSetWindowSize(window, w, h);
    }
}

bool apply(GLFWwindow* window, const Choice& c) {
    if (c.kind == Kind::Exclusive) return go_exclusive(window, c);
    leave(window);
    if (c.kind == Kind::Borderless) {
        const auto m = c.monitor.empty() ? monitors::of_window(glfwGetWin32Window(window)) : monitors::find(c.monitor);
        if (m.w <= 0) return false;
        monitors::set_full(window, true, &m);
        return true;
    }
    if (monitors::full()) monitors::set_full(window, false);
    size_window(window, c);
    return true;
}

} // namespace

std::vector<Mode> modes(const std::string& monitor) {
    std::vector<Mode> out;
    if (monitor.empty() || fake(monitor)) return out;
    const std::wstring dev = omsi::utf8_to_wide(monitor);
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(dev.c_str(), i, &dm); ++i) {
        if (dm.dmBitsPerPel < 32 || dm.dmPelsWidth < 800 || dm.dmPelsHeight < 600 || (dm.dmDisplayFlags & DM_INTERLACED)) continue;
        const Mode m{static_cast<int>(dm.dmPelsWidth), static_cast<int>(dm.dmPelsHeight),
                     dm.dmDisplayFrequency > 1 ? static_cast<int>(dm.dmDisplayFrequency) : 0};
        if (std::find(out.begin(), out.end(), m) == out.end()) out.push_back(m); // (once per way of scaling it)
    }
    std::sort(out.begin(), out.end(), [](const Mode& a, const Mode& b) {
        if (a.w != b.w) return a.w > b.w;
        return a.h != b.h ? a.h > b.h : a.hz > b.hz;
    });
    return out;
}

Choice now(GLFWwindow* window) {
    if (g_exclusive) return g_now;
    if (!window) window = g_window;
    Choice c;
    if (!window) return c;
    const auto m = monitors::of_window(glfwGetWin32Window(window));
    c.monitor = m.key;
    c.kind = monitors::full() ? Kind::Borderless : Kind::Window;
    if (c.kind == Kind::Borderless) c.mode = {m.w, m.h, 0};
    else glfwGetWindowSize(window, &c.mode.w, &c.mode.h);
    return c;
}

void ask(const Choice& c) { g_ask = c; }
bool exclusive() { return g_exclusive; }

void leave(GLFWwindow* window) {
    if (!g_exclusive) return;
    g_exclusive = false;
    g_before.reset(); // (nothing left to ask about)
    glfwSetWindowMonitor(window, nullptr, g_rect[0], g_rect[1], (std::max)(g_rect[2], 640), (std::max)(g_rect[3], 480), GLFW_DONT_CARE);
    if (g_was_max) glfwMaximizeWindow(window);
    log::info("display: out of exclusive");
}

void tick(GLFWwindow* window) {
    if (window != g_window) { // (another map opened from the same process: a new window)
        g_window = window;
        g_exclusive = g_started = false;
        g_ask.reset();
        g_back.reset();
        g_before.reset();
    }
    if (!window || !glfwGetWindowAttrib(window, GLFW_VISIBLE)) return; // (hidden until its first pictures)
    if (!g_started) {
        g_started = true;
        if (const auto kept = read(); kept && !g_ask && !(kept->kind == Kind::Window && monitors::full())) (void)apply(window, *kept);
        return;
    }
    if (g_ask) {
        const Choice want = *g_ask;
        g_ask.reset();
        const Choice was = g_before ? *g_before : g_back ? *g_back : now(window);
        g_back.reset();
        const bool done = apply(window, want);
        if (!done) {
            (void)apply(window, was);
            g_before.reset();
        } else if (want.kind == Kind::Exclusive) {
            g_before = was;
            g_until = Clock::now() + std::chrono::seconds(kSeconds);
        } else {
            g_before.reset();
            write(want);
        }
        return;
    }
    if (g_before && Clock::now() >= g_until) {
        log::info("display: nobody answered, back to what it was");
        go_back();
    }
    if (g_back) {
        const Choice c = *g_back;
        g_back.reset();
        (void)apply(window, c);
        return;
    }
    if (!g_exclusive) return;
    if (!glfwGetWindowMonitor(window)) { // (its monitor was unplugged: GLFW made it a window by itself)
        g_exclusive = false;
        g_before.reset();
        return;
    }
    // Another program in front (Alt+Tab, the Windows key): the window goes to the taskbar and the monitor gets its own
    // resolution back; GLFW sets this one again when it returns. The editor's own dialogs and second window are no such thing.
    if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
        g_other_since = -1.0;
        g_had_focus = false;
        return;
    }
    const HWND front = GetForegroundWindow();
    DWORD pid = 0;
    if (front) GetWindowThreadProcessId(front, &pid);
    // (coming back, Windows may leave the task switcher in front for a while: that is not leaving again)
    const double wait = g_had_focus ? 0.15 : 3.0;
    if (!front || pid == GetCurrentProcessId()) {
        g_other_since = -1.0;
        if (front) g_had_focus = true;
    } else if (g_other_since < 0.0) {
        g_other_since = glfwGetTime();
    } else if (glfwGetTime() - g_other_since > wait) {
        g_other_since = -1.0;
        glfwIconifyWindow(window);
    }
}

bool confirming(int& seconds_left) {
    if (!g_before || !g_exclusive) return false;
    const double s = std::chrono::duration<double>(g_until - Clock::now()).count();
    seconds_left = (std::clamp)(static_cast<int>(std::ceil(s)), 0, kSeconds);
    return true;
}

void keep() {
    if (!g_before) return;
    g_before.reset();
    write(g_now);
}

void go_back() {
    if (!g_before) return;
    // (done by tick: these are called while the interface draws)
    g_back = g_before;
    g_before.reset();
}

} // namespace omsi::ui::display
