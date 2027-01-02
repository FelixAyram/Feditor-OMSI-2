#include "omsi/online/tail.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>

namespace omsi::online {
namespace {
constexpr double kRad = 3.14159265358979323846 / 180.0;

struct Link {
    std::string behind;
    bool reversed = false;
    double front[3]{}, back[3]{};
};
bool read_link(const std::filesystem::path& file, Link& l) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return false;
    const auto line = [&](std::string& s) {
        if (!std::getline(f, s)) return false;
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
        return true;
    };
    const auto low = [](std::string s) {
        for (char& c : s) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        return s;
    };
    std::string s;
    for (int n = 0; n < 200000 && line(s); ++n) {
        if (s.empty() || s[0] != '[') continue;
        const auto k = low(s);
        if (k == "[couple_back]") {
            std::string turned;
            if (line(l.behind) && line(turned)) l.reversed = low(turned) == "true";
        } else if (k == "[coupling_front]" || k == "[coupling_back]") {
            double* p = k == "[coupling_front]" ? l.front : l.back;
            for (int i = 0; i < 3 && line(s); ++i) {
                const double v = std::strtod(s.c_str(), nullptr);
                p[i] = std::isfinite(v) ? (std::clamp)(v, -60.0, 60.0) : 0.0;
            }
        }
    }
    return true;
}
} // namespace

std::vector<Coupled> coupled_behind(const std::filesystem::path& bus) {
    std::vector<Coupled> out;
    Link lead;
    std::filesystem::path at = bus;
    if (!read_link(at, lead)) return out;
    while (out.size() < 3 && !lead.behind.empty()) {
        std::string name = lead.behind;
        for (char& c : name)
            if (c == '\\') c = '/';
        // (a file's own words: one beside it or under it, nowhere else)
        if (name[0] == '/' || name.find(':') != std::string::npos || name.find("..") != std::string::npos) break;
        Coupled c;
        c.file = at.parent_path() / std::filesystem::path(name);
        c.reversed = lead.reversed;
        c.lead_y = lead.back[1], c.lead_z = lead.back[2];
        Link own;
        if (!read_link(c.file, own)) break;
        const double* in = c.reversed ? own.back : own.front;
        c.own_y = in[1], c.own_z = in[2];
        at = c.file;
        out.push_back(std::move(c));
        if (out.back().reversed) break; // (what follows a part turned round hangs from its other end: left out)
        lead = own;
    }
    return out;
}

Stand Tail::follow(const Coupled& c, const Stand& lead, double wheels) {
    wheels = std::isfinite(wheels) ? (std::clamp)(wheels, 2.0, 20.0) : 6.0;
    const double h = lead.heading * kRad, hx = lead.x + std::sin(h) * c.lead_y, hy = lead.y + std::cos(h) * c.lead_y;
    double dx = hx - ax_, dy = hy - ay_;
    const double d = std::hypot(dx, dy);
    if (!any_ || !std::isfinite(d) || d > wheels + 15.0 || d < 0.01) dx = std::sin(h), dy = std::cos(h); // (put somewhere else: straight behind)
    double bent = std::remainder(std::atan2(dx, dy) - h, 360.0 * kRad);
    bent = (std::clamp)(bent, -kMost * kRad, kMost * kRad);
    const double own = h + bent;
    ax_ = hx - std::sin(own) * wheels, ay_ = hy - std::cos(own) * wheels, any_ = true;
    Stand s;
    // (its frame looks the other way when it is coupled by its other end)
    const double face = own + (c.reversed ? 180.0 * kRad : 0.0);
    s.x = hx - std::sin(face) * c.own_y, s.y = hy - std::cos(face) * c.own_y;
    s.z = lead.z + std::sin(lead.pitch * kRad) * c.lead_y + c.lead_z - c.own_z;
    s.heading = std::remainder(face / kRad, 360.0);
    s.pitch = c.reversed ? -lead.pitch : lead.pitch;
    return s;
}

} // namespace omsi::online
