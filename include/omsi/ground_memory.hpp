#pragma once
// The last ground the wheels were given, for where there is no answer yet (the map round there is still being read in):
// as high as the nearest of it. Not for a hole: there the ground is known, and the answer is how deep it is.

#include <array>
#include <cstddef>
#include <optional>

namespace omsi {

class GroundMemory {
public:
    void note(double x, double y, double z) {
        if (n_ > 0) {
            const auto& l = at_[(n_ - 1) % at_.size()];
            if ((x - l.x) * (x - l.x) + (y - l.y) * (y - l.y) < kApart * kApart) return;
        }
        at_[n_++ % at_.size()] = {x, y, z};
    }
    // (top: what is over it is not meant)
    [[nodiscard]] std::optional<double> nearest(double x, double y, double top) const {
        std::optional<double> z;
        double best = 0.0;
        for (std::size_t i = 0; i < n_ && i < at_.size(); ++i) {
            const auto& p = at_[i];
            const double d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y);
            if (p.z <= top && (!z || d < best)) best = d, z = p.z;
        }
        return z;
    }

private:
    static constexpr double kApart = 0.25; // (m)
    struct Point {
        double x = 0.0, y = 0.0, z = 0.0;
    };
    std::array<Point, 64> at_{};
    std::size_t n_ = 0;
};

} // namespace omsi
