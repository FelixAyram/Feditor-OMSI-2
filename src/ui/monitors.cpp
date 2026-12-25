#include "ui/monitors.hpp"

#include "omsi/logger.hpp"
#include "omsi/options.hpp"
#include "omsi/utf8_win32.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>

namespace omsi::ui::monitors {
namespace {

Prefs g_prefs;
bool g_read = false;
bool g_full = false, g_was_max = false;
int g_rect[4]{};
std::string g_ask;
bool g_asked = false;

std::filesystem::path file() { return options::editor_ui_prefs_path().parent_path() / "feditor_monitors.txt"; }

// the name on the monitor's own label ("DELL U2720Q"), "" when Windows does not know it
std::string model_of(const wchar_t* device) {
    UINT32 np = 0, nm = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS) return {};
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(np);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(nm);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths.data(), &nm, modes.data(), nullptr) != ERROR_SUCCESS) return {};
    for (UINT32 i = 0; i < np; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
        src.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(src), paths[i].sourceInfo.adapterId, paths[i].sourceInfo.id};
        if (DisplayConfigGetDeviceInfo(&src.header) != ERROR_SUCCESS || wcscmp(src.viewGdiDeviceName, device) != 0) continue;
        DISPLAYCONFIG_TARGET_DEVICE_NAME dst{};
        dst.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(dst), paths[i].targetInfo.adapterId, paths[i].targetInfo.id};
        if (DisplayConfigGetDeviceInfo(&dst.header) == ERROR_SUCCESS) return omsi::wide_to_utf8(dst.monitorFriendlyDeviceName);
    }
    return {};
}
int fakes() {
    static const int n = [] {
        const char* e = std::getenv("FEDITOR_FAKE_MONITORS");
        return e ? (std::clamp)(std::atoi(e), 0, 4) : 0;
    }();
    return n;
}

} // namespace

std::vector<Monitor> list() {
    std::vector<std::pair<Monitor, std::wstring>> found;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR h, HDC, LPRECT, LPARAM p) -> BOOL {
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(h, &mi)) return TRUE;
        Monitor m;
        m.key = omsi::wide_to_utf8(mi.szDevice);
        m.x = mi.rcMonitor.left, m.y = mi.rcMonitor.top;
        m.w = mi.rcMonitor.right - m.x, m.h = mi.rcMonitor.bottom - m.y;
        m.wx = mi.rcWork.left, m.wy = mi.rcWork.top;
        m.ww = mi.rcWork.right - m.wx, m.wh = mi.rcWork.bottom - m.wy;
        m.main = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        reinterpret_cast<decltype(found)*>(p)->push_back({m, mi.szDevice});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first.main > b.first.main; });
    // (asked once per monitor: Windows takes milliseconds to say it)
    static std::vector<std::pair<std::wstring, std::string>> s_models;
    std::vector<Monitor> out;
    for (auto& [m, dev] : found) {
        auto it = std::find_if(s_models.begin(), s_models.end(), [&, d = dev](const auto& e) { return e.first == d; });
        if (it == s_models.end()) it = s_models.insert(s_models.end(), {dev, model_of(dev.c_str())});
        const int parts = m.main && fakes() > 1 ? fakes() : 1;
        for (int k = 0; k < parts; ++k) {
            Monitor p = m;
            if (parts > 1) {
                p.key += "#" + std::to_string(k + 1);
                p.w = m.w / parts, p.x = m.x + k * p.w;
                p.wx = (std::max)(p.x, m.wx), p.ww = (std::min)(p.x + p.w, m.wx + m.ww) - p.wx;
                p.main = k == 0;
            }
            p.label = std::to_string(out.size() + 1) + ": " + (it->second.empty() ? std::string() : it->second + "  ") + std::to_string(p.w) + " x " +
                      std::to_string(p.h);
            out.push_back(std::move(p));
        }
    }
    return out;
}

Monitor of_window(HWND window) {
    const auto all = list();
    RECT r{};
    if (all.empty()) return {};
    if (!window || !GetWindowRect(window, &r)) return all.front();
    long long best = 0;
    std::size_t at = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& m = all[i];
        const long long w = (std::min)(static_cast<int>(r.right), m.x + m.w) - (std::max)(static_cast<int>(r.left), m.x);
        const long long h = (std::min)(static_cast<int>(r.bottom), m.y + m.h) - (std::max)(static_cast<int>(r.top), m.y);
        if (w > 0 && h > 0 && w * h > best) best = w * h, at = i;
    }
    return all[at];
}

Prefs& prefs() {
    if (g_read) return g_prefs;
    g_read = true;
    std::ifstream f(file());
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && l.back() == '\r') l.pop_back();
        const auto s = l.find(' ');
        if (s == std::string::npos) continue;
        const std::string k = l.substr(0, s), v = l.substr(s + 1);
        if (k == "open") g_prefs.open = v;
        else if (k == "open_full") g_prefs.open_full = v == "1";
        else if (k == "second_on") g_prefs.second_on = v == "1";
        else if (k == "second") g_prefs.second = v;
        else if (k == "put") g_prefs.put = v == "tools" ? Put::Tools : v == "view" ? Put::View : Put::Both;
    }
    return g_prefs;
}
void save() {
    const auto& p = prefs();
    std::ofstream f(file(), std::ios::trunc);
    if (!p.open.empty()) f << "open " << p.open << '\n';
    f << "open_full " << p.open_full << "\nsecond_on " << p.second_on << '\n';
    if (!p.second.empty()) f << "second " << p.second << '\n';
    f << "put " << (p.put == Put::Tools ? "tools" : p.put == Put::View ? "view" : "both") << '\n';
}
Monitor find(const std::string& key) {
    const auto all = list();
    for (const auto& m : all)
        if (m.key == key) return m;
    return all.empty() ? Monitor{} : all.front();
}

bool full() { return g_full; }
void set_full(GLFWwindow* window, const bool on, const Monitor* where) {
    if (on) {
        const Monitor m = where ? *where : of_window(glfwGetWin32Window(window));
        if (m.w <= 0) return;
        if (!g_full) {
            g_was_max = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) != 0;
            if (g_was_max) glfwRestoreWindow(window);
            glfwGetWindowPos(window, &g_rect[0], &g_rect[1]);
            glfwGetWindowSize(window, &g_rect[2], &g_rect[3]);
            glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
        }
        glfwSetWindowPos(window, m.x, m.y);
        glfwSetWindowSize(window, m.w, m.h);
        g_full = true;
    } else if (g_full) {
        glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_TRUE);
        glfwSetWindowPos(window, g_rect[0], g_rect[1]);
        glfwSetWindowSize(window, g_rect[2], g_rect[3]);
        if (g_was_max) glfwMaximizeWindow(window);
        g_full = false;
    }
    log::info(std::string("full screen ") + (g_full ? "on" : "off"));
}
void ask_full(const std::string& key) { g_ask = key, g_asked = true; }
bool take_ask(Monitor& out) {
    if (!g_asked) return false;
    g_asked = false;
    out = find(g_ask);
    return out.w > 0;
}

void place_first(GLFWwindow* window) {
    g_full = false; // (another map opened from the same process: a new window)
    const auto& p = prefs();
    if (p.open.empty() && !p.open_full) return;
    const Monitor m = p.open.empty() ? of_window(glfwGetWin32Window(window)) : find(p.open);
    if (m.w <= 0) return;
    // in the middle of it, title bar and all, no bigger than it
    int l = 0, t = 0, r = 0, b = 0, w = 0, h = 0;
    glfwGetWindowSize(window, &w, &h);
    glfwGetWindowFrameSize(window, &l, &t, &r, &b);
    w = (std::min)(w, m.ww - l - r), h = (std::min)(h, m.wh - t - b);
    if (w < 200 || h < 200) return;
    for (int k = 0; k < 2; ++k) { // (the second time with the size the other monitor's scale left it)
        glfwSetWindowPos(window, m.wx + (m.ww - w - l - r) / 2 + l, m.wy + (m.wh - h - t - b) / 2 + t);
        glfwSetWindowSize(window, w, h);
    }
    if (p.open_full) set_full(window, true, &m);
    log::info("opens on monitor " + m.label);
}

} // namespace omsi::ui::monitors
