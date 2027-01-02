#pragma once
// What is painted on the asphalt at a British bus stop: diagram 1025.1 of the Traffic Signs Regulations, as figure 13-71 of
// the Traffic Signs Manual, chapter 3, has it (Crown copyright, Open Government Licence v3.0; only its measures are used).
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "routegen/art.hpp"

namespace omsi::routegen {

// Shapes in yellow about its middle: y the way the bus goes, x to its right; kerb: -1 the kerb is on its left, 1 on its right.
// A solid line 200 mm wide by the kerb, marks of a metre with a metre between them round the other three sides, and BUS STOP
// across it, read by who drives up to it: BUS ahead of STOP, once for every 12 m.
[[nodiscard]] inline std::vector<std::vector<V2d>> british_bay(double half, double wide, double kerb) {
    std::vector<std::vector<V2d>> v;
    const auto rect = [&](double x0, double y0, double x1, double y1) {
        if (x0 > x1) std::swap(x0, x1);
        if (y0 > y1) std::swap(y0, y1);
        v.push_back({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
    };
    const double in = kerb * wide / 2, out = -in, step = kerb * wide / 3;
    rect(in - kerb * 0.02, -half + 0.05, in - kerb * 0.22, half - 0.05);
    for (const double y : {-half, half - 0.1}) rect(in, y, in - step, y + 0.1), rect(out + step, y, out, y + 0.1); // (a third, a gap, a third)
    // as many marks as fit, one at each corner
    const int marks = (std::max)(2, static_cast<int>(std::lround(half + 0.5)));
    const double each = 2 * half / (2 * marks - 1);
    for (int i = 0; i < marks; ++i) rect(out, -half + 2 * i * each, out + kerb * 0.1, -half + (2 * i + 1) * each);
    const int times = (std::max)(1, static_cast<int>(2 * half / 12));
    const double middle = -kerb * 0.06; // (between the two lines)
    for (int i = 0; i < times; ++i) {
        const double y = 2 * half * ((i + 0.5) / times - 0.5);
        for (const auto& [word, at, width] : {std::tuple{"BUS", 1.35, 1.60}, std::tuple{"STOP", -1.35, (std::min)(2.0, wide - 0.6)}})
            for (const auto& q : letter_strokes(word, width, 1.6, 0.16)) {
                std::vector<V2d> p;
                for (const V2d o : q) p.push_back({middle + o.x, y + at + o.y});
                v.push_back(std::move(p));
            }
    }
    return v;
}

} // namespace omsi::routegen
