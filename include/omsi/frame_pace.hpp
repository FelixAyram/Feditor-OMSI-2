#pragma once

// How much time the world goes on by in a frame, evened out. It can only be measured as the length of the frame before,
// and that one jumps by 1-2 ms with what the processor had to do, while the screen shows the pictures exactly evenly: the
// road under a bus at a steady speed went by in small jerks at a perfect 60 fps.
// While the frames wait for the screen, each one is taken for the whole number of its periods it is; what the clock says
// otherwise is kept and given back a little at a time (at most 2 % of a period a frame), so no real time is lost.
#include <algorithm>
#include <cmath>

namespace omsi {

class FramePace {
public:
    // raw: s since the last frame began. period: s between two pictures of the screen, 0 while the frames do not wait
    // for it (raw is given back as it is)
    double step(const double raw, const double period) {
        if (!(raw > 0.0)) return 0.0;
        double out = raw;
        if (!(period > 0.0)) {
            off_ = spread_ = 0.0;
            held_ = true;
        } else if (raw < 4.5 * period) { // (longer: something held it up, not the screen)
            const double n = (std::max)(1.0, std::floor(raw / period + 0.3));
            const double e = raw / period - n;
            // Held to the screen: over the last ~30 frames the differences cancel out. (With a variable refresh rate, or
            // a limit that is no part of the screen's rate, they do not, and the measured time is the right one.)
            off_ += (e - off_) / 30.0;
            spread_ += (std::fabs(e) - spread_) / 30.0;
            const double slack = held_ ? 2.0 : 1.0;
            held_ = std::fabs(off_) < 0.03 * slack && spread_ < 0.2 * slack;
            if (held_) {
                out = n * period;
                owed_ += raw - out;
            }
        }
        const double most = (std::min)(0.02 * (period > 0.0 ? period : raw), 0.5 * raw);
        const double pay = std::clamp(owed_ * 0.05, -most, most);
        owed_ -= pay;
        return out + pay;
    }

private:
    double off_ = 0.0, spread_ = 0.0; // of the frames from whole periods, in periods: the mean, and the mean size
    double owed_ = 0.0;               // s the clock is ahead of what was given out
    bool held_ = true;
};

} // namespace omsi
