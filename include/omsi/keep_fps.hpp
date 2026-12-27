#pragma once

// "Mantener FPS": watches how long the card and the main thread take for a picture and, while one of them does not fit in
// the time a picture has, does less of what is noticed least; all of it comes back once there is room again.
// It goes by whichever holds the picture up: a lower resolution helps the card only, less traffic the processor only.
// Late pictures with room on both sides (the disk, another program, the screen's own rhythm) change nothing.
// No graphics here and no clock of its own: src/test/keep_fps_test.cpp.
#include <algorithm>
#include <cmath>

namespace omsi {

class KeepFps {
public:
    enum class Bound { None, Card, Processor };

    struct In {
        double dt = 0.0;         // s since the last call
        double cpu_ms = 0.0;     // the main thread at work, its waits for the screen and the card left out
        double gpu_ms = 0.0;     // the card's time for a picture (0 = not known)
        double target_fps = 60.0;
        bool steady = true;      // false: loading, in the background, a test... : nothing is learned from this picture
        bool scale = false;      // the resolution may go down (the user's own switch)
        double scale_min = 0.7;  // of each side
    };

    // What is to be done less. All of it at 1 = as the user's settings say.
    struct Out {
        double scale = 1.0;     // of each side of the picture
        int reflect_every = 1;  // times as many pictures between two sides of the live reflections
        int mirror_slower = 1;  // the bus's mirrors, so many times less often
        int scripts_slower = 1; // the objects' scripts and lamps, so many times less often and nearer only
        double traffic = 1.0;   // of the cars asked for (none is taken off the road: fewer new ones come)
        bool operator==(const Out& o) const {
            return scale == o.scale && reflect_every == o.reflect_every && mirror_slower == o.mirror_slower &&
                   scripts_slower == o.scripts_slower && traffic == o.traffic;
        }
        bool operator!=(const Out& o) const { return !(*this == o); }
    };

    const Out& step(const In& in) {
        const double budget = 1000.0 / (std::clamp)(in.target_fps, 20.0, 500.0);
        if (!in.steady || !(in.dt > 0.0)) {
            over_card_ = over_cpu_ = room_card_ = room_cpu_ = 0.0;
            wait_ = (std::max)(wait_, kSettle);
            return out_;
        }
        const double dt = (std::min)(in.dt, 0.1);
        since_raise_ += dt;
        // (a card with little to do runs at a lower clock and takes nearly all of the time there is: with every picture
        //  still in time nothing is wrong. Only late pictures, two within a second, or a mean over the whole time say so)
        late_ = (std::max)(0.0, late_ - dt);
        if (in.dt > 1.25 * budget / 1000.0) late_ = (std::min)(3.0, late_ + 1.0);
        // (one long picture is no reason: it counts as one and a half at most, and the mean goes over about 15)
        if (in.gpu_ms > 0.0) card_ += ((std::min)(in.gpu_ms, budget * 1.5) - card_) * (card_ > 0.0 ? kMean : 1.0);
        cpu_ += ((std::min)(in.cpu_ms, budget * 1.5) - cpu_) * (cpu_ > 0.0 ? kMean : 1.0);
        if (!in.scale && scale_ < 1.0) scale_ = 1.0; // (switched off meanwhile)
        if (wait_ > 0.0) {
            wait_ -= dt; // (what was changed last is not in the times yet)
            return publish();
        }
        const auto count = [&](double& t, const bool on) { t = on ? t + dt : 0.0; };
        count(over_card_, card_ > budget * (late_ > 1.0 ? kFull : 1.0));
        count(over_cpu_, cpu_ > budget * (late_ > 1.0 ? kFull : 1.0));
        count(room_card_, card_ < budget * kRoom);
        count(room_cpu_, cpu_ < budget * kRoom);
        bound_ = over_card_ > 0.0 && card_ >= cpu_ ? Bound::Card : over_cpu_ > 0.0 ? Bound::Processor : over_card_ > 0.0 ? Bound::Card : Bound::None;

        if (over_card_ >= kSoon && shared_ < kShared) return shared(+1);
        if (over_cpu_ >= kSoon && shared_ < kShared) return shared(+1);
        if (over_card_ >= kSoon && in.scale) {
            const double least = (std::clamp)(in.scale_min, 0.5, 1.0);
            if (scale_ > least) {
                // (as if all of the card's time went with the number of pixels; what does not is asked for next time)
                const double want = scale_ * std::sqrt(budget * kAim / card_);
                return rescale((std::max)(least, (std::clamp)(want, scale_ - 0.1, scale_ - kScaleStep)));
            }
        }
        if (over_cpu_ >= kLater && far_ < kFar) return cars(+1);

        // Back again, the last thing first and one at a time. What had to be taken back at once waits longer each time.
        if (scale_ < 1.0 && room_card_ >= hold_ * 0.5) {
            const double up = (std::min)(1.0, scale_ + kScaleStep * 2.0);
            if (card_ * (up * up) / (scale_ * scale_) < budget * kBack) return rescale(up);
        }
        if (far_ > 0 && room_cpu_ >= hold_ * 2.0) return cars(-1);
        if (shared_ > 0 && far_ == 0 && scale_ >= 1.0 && room_card_ >= hold_ && room_cpu_ >= hold_) return shared(-1);
        if (since_raise_ > 60.0) hold_ = kHold;
        return publish();
    }

    void reset() { *this = KeepFps{}; }
    [[nodiscard]] const Out& out() const { return out_; }
    [[nodiscard]] Bound bound() const { return bound_; }
    [[nodiscard]] double card_ms() const { return card_; }
    [[nodiscard]] double cpu_ms() const { return cpu_; }
    [[nodiscard]] double hold() const { return hold_; }

private:
    static constexpr double kMean = 0.07;
    static constexpr double kFull = 0.94;  // of the time a picture has: over it the next small thing makes it late
    static constexpr double kAim = 0.86;
    static constexpr double kBack = 0.88;  // the resolution goes up only if it is thought to stay under this
    static constexpr double kRoom = 0.78;
    static constexpr double kSoon = 0.12;  // s
    static constexpr double kLater = 0.6;
    static constexpr double kSettle = 0.2; // s until a change shows in the times
    static constexpr double kHold = 2.0;   // s of room before anything comes back
    static constexpr double kHoldMost = 32.0;
    static constexpr double kScaleStep = 1.0 / 64.0;
    static constexpr int kShared = 2;      // steps that help both sides
    static constexpr int kFar = 4;         // steps that help the processor only

    void moved(const bool down) {
        if (down) {
            if (since_raise_ < 6.0) hold_ = (std::min)(kHoldMost, hold_ * 2.0); // (it was too early)
            since_raise_ = 1.0e9;
        } else {
            since_raise_ = 0.0;
        }
        over_card_ = over_cpu_ = room_card_ = room_cpu_ = 0.0;
        wait_ = kSettle;
    }
    const Out& shared(const int by) {
        shared_ += by;
        moved(by > 0);
        return publish();
    }
    const Out& cars(const int by) {
        far_ += by;
        moved(by > 0);
        return publish();
    }
    const Out& rescale(const double to) {
        const bool down = to < scale_;
        // (the mean follows at once: waiting for it, one step too many was taken)
        if (card_ > 0.0) card_ *= (to * to) / (scale_ * scale_);
        scale_ = to;
        const double room = room_card_;
        moved(down);
        if (!down) room_card_ = room * 0.8; // (upwards in small steps, one after the other)
        return publish();
    }
    const Out& publish() {
        out_.scale = scale_;
        out_.reflect_every = 1 << shared_;
        out_.mirror_slower = shared_ + 1;
        out_.scripts_slower = far_ > 0 ? 2 : 1;
        out_.traffic = far_ > 1 ? 1.0 - 0.15 * (far_ - 1) : 1.0;
        return out_;
    }

    Out out_;
    Bound bound_ = Bound::None;
    double card_ = 0.0, cpu_ = 0.0;                                                // ms, evened out
    double over_card_ = 0.0, over_cpu_ = 0.0, room_card_ = 0.0, room_cpu_ = 0.0; // s in a row
    double late_ = 0.0; // late pictures of a moment ago: one more each, one less a second
    double wait_ = 0.0, hold_ = kHold, since_raise_ = 1.0e9;
    double scale_ = 1.0;
    int shared_ = 0, far_ = 0;
};

} // namespace omsi
